// Loops over structs of equal numbers as loops over the numbers (see flatten_lanes.hpp).
//
// Compiled as C++20 (CMakeLists.txt): LLVM's AliasAnalysis.h destroys a vector of an incomplete type in an inline
// constructor, which the constexpr vector of newer C++ refuses.
#include "edax/flatten_lanes.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/MemoryLocation.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/Analysis/ScalarEvolutionExpressions.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/ScalarEvolutionExpander.h"
#include "llvm/Transforms/Utils/ValueMapper.h"

namespace edax {

namespace {

struct FlattenLanes : llvm::PassInfoMixin<FlattenLanes> {
    // One load or store of the loop: where it starts and which number of its struct it is.
    struct Access {
        llvm::Instruction* in = nullptr;
        const llvm::SCEV*  start = nullptr;
        llvm::Type*        type = nullptr;
        uint64_t           size = 0;
        uint64_t           stride = 0;
    };
    struct Plan {
        llvm::Loop*                                   loop = nullptr;
        uint64_t                                      lanes = 0;
        const llvm::SCEV*                             back_edges = nullptr;
        std::vector<llvm::Instruction*>               kept;      // the first lane's instructions, in order
        llvm::DenseMap<llvm::Instruction*, Access>    accesses;
    };

    static llvm::Value* address_of(llvm::Instruction* in) {
        if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(in)) return ld->isSimple() ? ld->getPointerOperand() : nullptr;
        if (auto* st = llvm::dyn_cast<llvm::StoreInst>(in)) return st->isSimple() ? st->getPointerOperand() : nullptr;
        return nullptr;
    }

    // How far `b` starts after `a`, when that is known.
    static std::optional<int64_t> distance(const llvm::SCEV* a, const llvm::SCEV* b, llvm::ScalarEvolution& se) {
        if (a->getType() != b->getType()) return std::nullopt;
        auto* d = llvm::dyn_cast<llvm::SCEVConstant>(se.getMinusSCEV(b, a));
        if (!d || d->getAPInt().getSignificantBits() > 64) return std::nullopt;
        return d->getAPInt().getSExtValue();
    }

    // Whether `b` is computed in lane `lane` the way `a` is in lane 0; fills in what both use.
    static bool same_work(llvm::Value* a, llvm::Value* b, uint64_t lane, Plan& p, llvm::DenseMap<llvm::Value*, llvm::Value*>& pairs,
                          llvm::SmallPtrSetImpl<llvm::Instruction*>& used, llvm::ScalarEvolution& se, int depth = 0) {
        auto* x = llvm::dyn_cast<llvm::Instruction>(a);
        auto* y = llvm::dyn_cast<llvm::Instruction>(b);
        bool  x_in = x && p.loop->contains(x);
        bool  y_in = y && p.loop->contains(y);
        if (!x_in && !y_in) return a == b;
        if (x_in != y_in || depth > 32) return false;
        if (auto it = pairs.find(b); it != pairs.end()) return it->second == a;
        if (x->getOpcode() != y->getOpcode() || x->getType() != y->getType()) return false;
        if (llvm::isa<llvm::LoadInst>(x)) {
            auto from = p.accesses.find(x), to = p.accesses.find(y);
            if (from == p.accesses.end() || to == p.accesses.end()) return false;
            auto d = distance(from->second.start, to->second.start, se);
            if (!d || *d != int64_t(lane * from->second.size)) return false;
        } else if (llvm::isa<llvm::BinaryOperator>(x) || llvm::isa<llvm::UnaryOperator>(x) || llvm::isa<llvm::CastInst>(x) ||
                   llvm::isa<llvm::CmpInst>(x) || llvm::isa<llvm::SelectInst>(x) || llvm::isa<llvm::IntrinsicInst>(x)) {
            if (x->mayReadOrWriteMemory() || !llvm::isSafeToSpeculativelyExecute(x) || !x->isSameOperationAs(y)) return false;
            if (auto* call = llvm::dyn_cast<llvm::IntrinsicInst>(x)) {
                if (call->getIntrinsicID() != llvm::cast<llvm::IntrinsicInst>(y)->getIntrinsicID()) return false;
            }
            for (unsigned i = 0; i < x->getNumOperands(); ++i) {
                if (!same_work(x->getOperand(i), y->getOperand(i), lane, p, pairs, used, se, depth + 1)) return false;
            }
        } else {
            return false;
        }
        pairs[b] = a;
        used.insert(x);
        used.insert(y);
        return true;
    }

    static std::optional<Plan> plan(llvm::Loop& l, llvm::ScalarEvolution& se, llvm::AAResults& aa) {
        llvm::BasicBlock* body = l.getHeader();
        if (l.getNumBlocks() != 1 || !l.getLoopPreheader() || !l.getExitBlock() || l.getExitingBlock() != body) return std::nullopt;
        auto* back = llvm::dyn_cast<llvm::BranchInst>(body->getTerminator());
        if (!back || !back->isConditional()) return std::nullopt;
        Plan p;
        p.loop = &l;
        p.back_edges = se.getBackedgeTakenCount(&l);
        if (llvm::isa<llvm::SCEVCouldNotCompute>(p.back_edges)) return std::nullopt;
        const llvm::DataLayout&  layout = body->getModule()->getDataLayout();
        std::vector<Access*>     stores, loads;
        std::vector<llvm::Instruction*> memory;
        for (llvm::Instruction& in : *body) {
            for (llvm::User* u : in.users()) {
                if (!l.contains(llvm::cast<llvm::Instruction>(u))) return std::nullopt;   // a sum, or the last value of something
            }
            if (!in.mayReadOrWriteMemory() && !in.mayHaveSideEffects()) continue;
            llvm::Value* address = address_of(&in);
            if (!address) return std::nullopt;
            auto* at = llvm::dyn_cast<llvm::SCEVAddRecExpr>(se.getSCEV(address));
            if (!at || at->getLoop() != &l || !at->isAffine()) return std::nullopt;
            auto* step = llvm::dyn_cast<llvm::SCEVConstant>(at->getStepRecurrence(se));
            llvm::Type* type = llvm::getLoadStoreType(&in);
            if (!step || !step->getAPInt().isStrictlyPositive() || !(type->isFloatingPointTy() || type->isIntegerTy())) return std::nullopt;
            uint64_t size = layout.getTypeStoreSize(type).getFixedValue();
            if (layout.getTypeSizeInBits(type).getFixedValue() != size * 8 || layout.getTypeAllocSize(type).getFixedValue() != size) return std::nullopt;
            uint64_t stride = step->getAPInt().getZExtValue();
            if (stride % size != 0) return std::nullopt;
            if (p.lanes == 0) p.lanes = stride / size;
            if (stride != p.lanes * size) return std::nullopt;
            p.accesses[&in] = Access{&in, at->getStart(), type, size, stride};
            memory.push_back(&in);
            if (memory.size() > 64) return std::nullopt;
        }
        if (p.lanes < 2 || p.lanes > 4) return std::nullopt;

        // The stores in groups of K neighbours.
        std::vector<std::vector<Access*>> groups;
        for (llvm::Instruction* in : memory) {
            if (!llvm::isa<llvm::StoreInst>(in)) continue;
            Access* a = &p.accesses[in];
            bool    placed = false;
            for (auto& g : groups) {
                auto d = distance(g[0]->start, a->start, se);
                if (!d || g[0]->type != a->type) continue;
                if (*d <= -int64_t(a->stride) || *d >= int64_t(a->stride)) continue;
                g.push_back(a);
                placed = true;
                break;
            }
            if (!placed) groups.push_back({a});
        }
        if (groups.empty()) return std::nullopt;
        llvm::SmallPtrSet<llvm::Instruction*, 32> used, first;
        for (auto& g : groups) {
            if (g.size() != p.lanes) return std::nullopt;
            std::sort(g.begin(), g.end(), [&](Access* a, Access* b) { return *distance(a->start, b->start, se) > 0; });
            for (uint64_t k = 1; k < p.lanes; ++k) {
                if (*distance(g[0]->start, g[k]->start, se) != int64_t(k * g[0]->size)) return std::nullopt;
            }
        }
        for (uint64_t k = 1; k < p.lanes; ++k) {
            llvm::DenseMap<llvm::Value*, llvm::Value*> pairs;
            for (auto& g : groups) {
                auto* a = llvm::cast<llvm::StoreInst>(g[0]->in);
                auto* b = llvm::cast<llvm::StoreInst>(g[k]->in);
                if (!same_work(a->getValueOperand(), b->getValueOperand(), k, p, pairs, used, se)) return std::nullopt;
            }
            // Nothing of lane 0 may be another lane's too (its own reads are not at the other's place).
            for (auto& [theirs, ours] : pairs) first.insert(llvm::cast<llvm::Instruction>(ours));
            for (auto& [theirs, ours] : pairs) {
                if (first.count(llvm::cast<llvm::Instruction>(theirs))) return std::nullopt;
            }
        }
        for (auto& g : groups) {
            first.insert(g[0]->in);
            for (Access* a : g) used.insert(a->in);
        }
        // Every read must be one the stores were made from: a read of its own would have to stay.
        for (llvm::Instruction* in : memory) {
            if (!used.count(in)) return std::nullopt;
        }
        // The order of the numbers within a round: a store against every access of another struct.
        for (llvm::Instruction* x : memory) {
            if (!llvm::isa<llvm::StoreInst>(x) || !first.count(x)) continue;
            for (llvm::Instruction* y : memory) {
                if (y == x || !first.count(y)) continue;
                if (auto d = distance(p.accesses[x].start, p.accesses[y].start, se)) {
                    if (*d == 0 && p.accesses[x].size == p.accesses[y].size) continue;                        // the same struct
                    if (*d >= int64_t(p.accesses[x].stride) || *d <= -int64_t(p.accesses[y].stride)) continue;   // another struct
                    return std::nullopt;
                }
                llvm::MemoryLocation a(address_of(x), llvm::LocationSize::beforeOrAfterPointer(), x->getAAMetadata());
                llvm::MemoryLocation b(address_of(y), llvm::LocationSize::beforeOrAfterPointer(), y->getAAMetadata());
                if (!aa.isNoAlias(a, b)) return std::nullopt;
            }
        }
        for (llvm::Instruction& in : *body) {
            if (first.count(&in)) p.kept.push_back(&in);
        }
        return p;
    }

    // Puts the loop over the numbers in the place of the loop over the structs.
    static bool flatten(Plan& p, llvm::ScalarEvolution& se) {
        llvm::BasicBlock* before = p.loop->getLoopPreheader();
        llvm::BasicBlock* body = p.loop->getHeader();
        llvm::BasicBlock* exit = p.loop->getExitBlock();
        llvm::Instruction* at = before->getTerminator();
        llvm::SCEVExpander expander(se, body->getModule()->getDataLayout(), "flat");
        if (!expander.isSafeToExpandAt(p.back_edges, at)) return false;
        for (llvm::Instruction* in : p.kept) {
            if (auto it = p.accesses.find(in); it != p.accesses.end() && !expander.isSafeToExpandAt(it->second.start, at)) return false;
        }
        llvm::IRBuilder<> top(at);
        llvm::Type*  word = top.getInt64Ty();
        llvm::Value* rounds = top.CreateZExtOrTrunc(expander.expandCodeFor(p.back_edges, p.back_edges->getType(), at), word);
        // The structs lie in memory, so their numbers can be counted in 64 bits.
        llvm::Value* total = top.CreateMul(top.CreateAdd(rounds, top.getInt64(1), "", true), top.getInt64(p.lanes), "flat.count", true, true);
        llvm::DenseMap<llvm::Instruction*, llvm::Value*> starts;
        for (llvm::Instruction* in : p.kept) {
            if (auto it = p.accesses.find(in); it != p.accesses.end()) starts[in] = expander.expandCodeFor(it->second.start, address_of(in)->getType(), at);
        }
        llvm::BasicBlock* flat = llvm::BasicBlock::Create(body->getContext(), body->getName() + ".flat", body->getParent(), body);
        llvm::IRBuilder<> ir(flat);
        llvm::PHINode*    index = ir.CreatePHI(word, 2, "flat.index");
        llvm::ValueToValueMapTy map;
        for (llvm::Instruction* in : p.kept) {
            llvm::Instruction* made = in->clone();
            if (auto it = starts.find(in); it != starts.end()) {
                ir.SetCurrentDebugLocation(in->getDebugLoc());
                llvm::Value* address = ir.CreateInBoundsGEP(p.accesses[in].type, it->second, index);
                made->setOperand(llvm::isa<llvm::LoadInst>(in) ? llvm::LoadInst::getPointerOperandIndex() : llvm::StoreInst::getPointerOperandIndex(), address);
                // Only the first number of a struct has the struct's alignment.
                llvm::Align natural(p.accesses[in].size);
                if (auto* ld = llvm::dyn_cast<llvm::LoadInst>(made)) ld->setAlignment(std::min(ld->getAlign(), natural));
                if (auto* st = llvm::dyn_cast<llvm::StoreInst>(made)) st->setAlignment(std::min(st->getAlign(), natural));
            }
            ir.Insert(made);
            llvm::RemapInstruction(made, map, llvm::RF_NoModuleLevelChanges | llvm::RF_IgnoreMissingLocals);
            map[in] = made;
        }
        auto*        back = llvm::cast<llvm::BranchInst>(body->getTerminator());
        ir.SetCurrentDebugLocation(back->getDebugLoc());
        llvm::Value* next = ir.CreateAdd(index, ir.getInt64(1), "flat.next", true, true);
        llvm::BranchInst* again = ir.CreateCondBr(ir.CreateICmpEQ(next, total), exit, flat);
        if (llvm::MDNode* id = back->getMetadata(llvm::LLVMContext::MD_loop)) again->setMetadata(llvm::LLVMContext::MD_loop, id);
        index->addIncoming(ir.getInt64(0), before);
        index->addIncoming(next, flat);
        exit->replacePhiUsesWith(body, flat);
        before->getTerminator()->replaceSuccessorWith(body, flat);
        return true;
    }

    llvm::PreservedAnalyses run(llvm::Function& fn, llvm::FunctionAnalysisManager& fam) {
        if (fn.hasOptNone() || fn.hasMinSize()) return llvm::PreservedAnalyses::all();
        llvm::LoopInfo&        li = fam.getResult<llvm::LoopAnalysis>(fn);
        llvm::ScalarEvolution& se = fam.getResult<llvm::ScalarEvolutionAnalysis>(fn);
        llvm::AAResults&       aa = fam.getResult<llvm::AAManager>(fn);
        std::vector<Plan>      plans;
        for (llvm::Loop* l : li.getLoopsInPreorder()) {
            if (auto p = plan(*l, se, aa)) plans.push_back(std::move(*p));
        }
        std::vector<llvm::BasicBlock*> gone;
        for (Plan& p : plans) {
            llvm::BasicBlock* body = p.loop->getHeader();
            if (flatten(p, se)) gone.push_back(body);
        }
        if (gone.empty()) return llvm::PreservedAnalyses::all();
        llvm::DeleteDeadBlocks(gone);
        return llvm::PreservedAnalyses::none();
    }
};

} // namespace

void add_flatten_lanes(llvm::FunctionPassManager& fpm) { fpm.addPass(FlattenLanes()); }

} // namespace edax
