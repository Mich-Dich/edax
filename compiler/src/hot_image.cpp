// The image of a hot-reloaded program (dynamic libraries, "Hot reload of programs").
//
// A program built for hot reload is a small runner and an image, `<name>.hot.so`, with all of the
// program's code. std::hot_reload, in the first image, watches the image's file; when a build
// replaces it, it loads the new file as a second image (dlopen, under another name) and connects
// it to the running program:
//
//   functions  Each function begins with
//                  %to = load atomic ptr @slot        ; the function itself, until a newer image
//                  br (%to == @f), body, forward      ; has a function of the same name and type
//                forward:
//                  tail call %to(<the arguments>)
//              The runtime stores the new code into the slots of the older images, so whatever
//              calls old code (a direct call in old code, a function pointer, a vtable, a closure
//              made before the reload) runs the newest. A function that is running keeps running
//              its old code until it returns; what it calls is new.
//   variables  Each use of a global variable loads its address from a cell first. The cells of a
//              new image point at the storage of the image that had the variable first, so every
//              image works on the same state. Thread-locals go through an accessor function the
//              same way (each thread's copy lives in the first image's TLS block).
//   types      The table lists each struct type with a hash of its layout. A new image whose types
//              were laid out differently can't share the old objects: the runtime restarts the
//              program instead.
//
// Constants whose address doesn't matter (string literals and other private or unnamed_addr
// constants) are each image's own. Everything but `edax_hot_main` and `edax_hot_image` is
// hidden, so each image binds to its own functions and variables.

#include "edax/hot_image.hpp"

#include "llvm/IR/Constants.h"
#include "llvm/IR/DebugInfoMetadata.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/ReplaceConstant.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace edax {

namespace {

constexpr std::uint64_t image_magic = 0x31544F4858414445;   // "EDAXHOT1"
constexpr std::uint64_t dynamic     = 1;                    // variable flags: initialized by edax_init_globals
constexpr std::uint64_t thread      = 2;                    // a thread-local: storage and cell hold its accessor

std::uint64_t fnv1a(std::string_view text) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (char c : text) {
        h ^= static_cast<unsigned char>(c);
        h *= 0x100000001b3ull;
    }
    return h;
}

// A type as LLVM writes it; a named struct by its name (its layout is in the type table).
std::string printed(const llvm::Type* t) {
    std::string             s;
    llvm::raw_string_ostream os(s);
    t->print(os, false, true);
    return os.str();
}

std::string printed(const llvm::Constant* c) {
    std::string             s;
    llvm::raw_string_ostream os(s);
    c->print(os);
    return os.str();
}

std::string layout_of(llvm::StructType* st) {
    std::string s = st->isPacked() ? "<{" : "{";
    for (llvm::Type* e : st->elements()) s += printed(e) + ",";
    return s + (st->isPacked() ? "}>" : "}");
}

// What a caller and the code in a slot must agree on: the type, the parameters' and result's
// attributes (sret, byval, ...), and for a lambda its captures (the "edax-env" attribute).
std::uint64_t signature_hash(const llvm::Function& f) {
    std::string s = printed(f.getFunctionType()) + "|" + std::to_string(f.getCallingConv());
    const llvm::AttributeList& attributes = f.getAttributes();
    s += "|" + attributes.getRetAttrs().getAsString();
    for (unsigned i = 0; i < f.arg_size(); ++i) s += "|" + attributes.getParamAttrs(i).getAsString();
    if (f.hasFnAttribute("edax-env")) s += "|" + f.getFnAttribute("edax-env").getValueAsString().str();
    return fnv1a(s);
}

std::uint64_t variable_hash(const llvm::GlobalVariable& g) {
    std::string s = printed(g.getValueType()) + (g.isThreadLocal() ? "|tls" : "");
    if (g.isConstant() && g.hasInitializer()) s += "|" + printed(g.getInitializer());
    return fnv1a(s);
}

void globals_in(llvm::Value* v, std::set<llvm::GlobalVariable*>& out, std::set<llvm::Value*>& seen) {
    if (!seen.insert(v).second) return;
    if (auto* g = llvm::dyn_cast<llvm::GlobalVariable>(v)) {
        out.insert(g);
        return;
    }
    if (auto* c = llvm::dyn_cast<llvm::Constant>(v); c && !llvm::isa<llvm::GlobalValue>(c)) {
        for (llvm::Use& op : c->operands()) globals_in(op.get(), out, seen);
    }
}

// The variables that `edax_init_globals` (the program's start) gives their values: a new image
// that adds or changes one can't share the state, its value would never be computed.
std::set<llvm::GlobalVariable*> initialized_at_start(llvm::Module& mod) {
    std::set<llvm::GlobalVariable*> out;
    llvm::Function*                 init = mod.getFunction("edax_init_globals");
    if (!init) return out;
    std::set<llvm::Function*> fns{init};
    for (llvm::BasicBlock& bb : *init) {
        for (llvm::Instruction& i : bb) {
            if (auto* call = llvm::dyn_cast<llvm::CallInst>(&i); call && call->getCalledFunction()) fns.insert(call->getCalledFunction());
        }
    }
    std::set<llvm::Value*> seen;
    for (llvm::Function* f : fns) {
        for (llvm::BasicBlock& bb : *f) {
            for (llvm::Instruction& i : bb) {
                for (llvm::Use& op : i.operands()) globals_in(op.get(), out, seen);
            }
        }
    }
    return out;
}

llvm::GlobalVariable* pointer_cell(llvm::Module& mod, llvm::Constant* initial, const std::string& name) {
    auto* ptr = llvm::PointerType::get(mod.getContext(), 0);
    auto* g   = new llvm::GlobalVariable(mod, ptr, false, llvm::GlobalValue::InternalLinkage, initial, name);
    g->setAlignment(llvm::Align(8));
    return g;
}

// Replaces the uses of `g` in instructions (outside `skip`) with what `make` builds at the use.
template<typename Make>
void replace_uses(llvm::GlobalVariable* g, const llvm::Function* skip, Make make) {
    llvm::convertUsersOfConstantsToInstructions({g});
    std::vector<llvm::Use*> uses;
    for (llvm::Use& u : g->uses()) {
        auto* i = llvm::dyn_cast<llvm::Instruction>(u.getUser());
        if (i && i->getFunction() != skip) uses.push_back(&u);
    }
    std::map<std::pair<llvm::PHINode*, llvm::BasicBlock*>, llvm::Value*> at_edge;   // one value per incoming block
    for (llvm::Use* u : uses) {
        auto* user = llvm::cast<llvm::Instruction>(u->getUser());
        if (auto* phi = llvm::dyn_cast<llvm::PHINode>(user)) {
            llvm::BasicBlock* from = phi->getIncomingBlock(*u);
            llvm::Value*&     v    = at_edge[{phi, from}];
            if (!v) {
                llvm::IRBuilder<> b(from->getTerminator());
                v = make(b);
            }
            u->set(v);
            continue;
        }
        llvm::IRBuilder<> b(user);
        u->set(make(b));
    }
}

// The jump to the newest code at the start of `f`.
void add_forwarding(llvm::Function& f, llvm::GlobalVariable* slot) {
    llvm::LLVMContext& ctx   = f.getContext();
    llvm::BasicBlock*  body  = &f.getEntryBlock();
    std::vector<llvm::AllocaInst*> allocas;   // stay in the entry block: static stack slots
    for (llvm::Instruction& i : *body) {
        if (auto* a = llvm::dyn_cast<llvm::AllocaInst>(&i); a && llvm::isa<llvm::Constant>(a->getArraySize())) allocas.push_back(a);
    }
    llvm::BasicBlock* check   = llvm::BasicBlock::Create(ctx, "hot.check", &f, body);
    llvm::BasicBlock* forward = llvm::BasicBlock::Create(ctx, "hot.forward", &f, body);
    for (llvm::AllocaInst* a : allocas) a->moveBefore(*check, check->end());
    llvm::IRBuilder<> b(check);
    if (llvm::DISubprogram* sp = f.getSubprogram()) b.SetCurrentDebugLocation(llvm::DILocation::get(ctx, 0, 0, sp));
    llvm::LoadInst* to = b.CreateAlignedLoad(llvm::PointerType::get(ctx, 0), slot, llvm::Align(8), "hot.to");
    to->setAtomic(llvm::AtomicOrdering::Monotonic);
    b.CreateCondBr(b.CreateICmpEQ(to, &f), body, forward);
    b.SetInsertPoint(forward);
    std::vector<llvm::Value*> args;
    for (llvm::Argument& a : f.args()) args.push_back(&a);
    llvm::CallInst* call = b.CreateCall(f.getFunctionType(), to, args);
    call->setCallingConv(f.getCallingConv());
    const llvm::AttributeList&        own = f.getAttributes();
    std::vector<llvm::AttributeSet>   params;
    for (unsigned i = 0; i < f.arg_size(); ++i) params.push_back(own.getParamAttrs(i));
    call->setAttributes(llvm::AttributeList::get(ctx, llvm::AttributeSet(), own.getRetAttrs(), params));
    call->setTailCallKind(llvm::CallInst::TCK_Tail);   // a hint: musttail fails for some signatures (x86, byval)
    if (f.getReturnType()->isVoidTy()) b.CreateRetVoid();
    else b.CreateRet(call);
}

bool forwarded(const llvm::Function& f) {
    if (f.isDeclaration() || f.isIntrinsic() || f.isVarArg()) return false;
    if (f.hasFnAttribute(llvm::Attribute::AlwaysInline) || f.hasFnAttribute(llvm::Attribute::Naked)) return false;
    return f.getName() != "edax_hot_main";
}

bool shared(const llvm::GlobalVariable& g) {
    if (g.isDeclaration() || g.getName().starts_with("llvm.") || g.getName().starts_with("__llvm") || g.getName().starts_with("__hot.")) return false;
    if (g.isConstant()) return !g.hasPrivateLinkage() && !g.hasGlobalUnnamedAddr() && !g.hasAtLeastLocalUnnamedAddr();
    return true;
}

// The names of what the image adds are made from the names of functions and variables, so that
// they are the same in the next build (the object cache compares the units' IR).
llvm::Constant* name_constant(llvm::Module& mod, llvm::StringRef kind, llvm::StringRef name) {
    llvm::Constant* text = llvm::ConstantDataArray::getString(mod.getContext(), name);
    auto* g = new llvm::GlobalVariable(mod, text->getType(), true, llvm::GlobalValue::PrivateLinkage, text,
                                       ("__hot.name." + kind + "." + name).str());
    g->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    return g;
}

llvm::Constant* table_of(llvm::Module& mod, llvm::StructType* row, const std::vector<llvm::Constant*>& rows, const char* name) {
    auto* type = llvm::ArrayType::get(row, rows.size());
    auto* g    = new llvm::GlobalVariable(mod, type, true, llvm::GlobalValue::InternalLinkage, llvm::ConstantArray::get(type, rows), name);
    return g;
}

} // namespace

bool prepare_hot_image(llvm::Module& mod, std::string& error) {
    llvm::LLVMContext& ctx = mod.getContext();
    auto*              ptr = llvm::PointerType::get(ctx, 0);
    auto*              i64 = llvm::Type::getInt64Ty(ctx);
    llvm::Function*    main = mod.getFunction("main");
    if (!main || main->isDeclaration()) {
        error = "a program built for hot reload needs a 'main'";
        return false;
    }
    main->setName("edax_hot_main");

    std::set<llvm::GlobalVariable*> at_start = initialized_at_start(mod);
    std::vector<llvm::Function*>    functions;
    for (llvm::Function& f : mod) {
        if (forwarded(f)) functions.push_back(&f);
    }
    std::vector<llvm::GlobalVariable*> variables;
    for (llvm::GlobalVariable& g : mod.globals()) {
        if (shared(g)) variables.push_back(&g);
    }

    // Variables: through cells (thread-locals: through accessors in cells).
    struct Variable {
        llvm::GlobalVariable* g;
        llvm::Constant*       storage;   // the variable, or a thread-local's accessor
        llvm::GlobalVariable* cell;
    };
    std::vector<Variable> shared_variables;
    for (llvm::GlobalVariable* g : variables) {
        if (g->isThreadLocal()) {
            g->setThreadLocalMode(llvm::GlobalValue::LocalDynamicTLSModel);   // in a shared library
            auto* accessor = llvm::Function::Create(llvm::FunctionType::get(ptr, false), llvm::GlobalValue::InternalLinkage,
                                                    "__hot.tls." + g->getName(), &mod);
            accessor->addFnAttr(llvm::Attribute::NoInline);
            llvm::IRBuilder<> b(llvm::BasicBlock::Create(ctx, "entry", accessor));
            b.CreateRet(g);
            llvm::GlobalVariable* cell = pointer_cell(mod, accessor, ("__hot.tls_cell." + g->getName()).str());
            replace_uses(g, accessor, [&](llvm::IRBuilder<>& at) {
                llvm::Value* fn = at.CreateAlignedLoad(ptr, cell, llvm::Align(8), "hot.tls");
                return at.CreateCall(llvm::FunctionType::get(ptr, false), fn, {}, "hot.tls_at");
            });
            shared_variables.push_back({g, accessor, cell});
        } else {
            llvm::GlobalVariable* cell = pointer_cell(mod, g, ("__hot.cell." + g->getName()).str());
            replace_uses(g, nullptr, [&](llvm::IRBuilder<>& at) { return at.CreateAlignedLoad(ptr, cell, llvm::Align(8), "hot.at"); });
            shared_variables.push_back({g, g, cell});
        }
    }

    // Functions: a slot each, and the jump to it.
    std::vector<std::pair<llvm::Function*, llvm::GlobalVariable*>> slots;
    for (llvm::Function* f : functions) {
        llvm::GlobalVariable* slot = pointer_cell(mod, f, ("__hot.slot." + f->getName()).str());
        add_forwarding(*f, slot);
        slots.push_back({f, slot});
    }

    // The table.
    auto* function_row = llvm::StructType::create(ctx, {ptr, i64, ptr, ptr}, "edax.hot.function");
    auto* variable_row = llvm::StructType::create(ctx, {ptr, i64, ptr, ptr, i64}, "edax.hot.variable");
    auto* type_row     = llvm::StructType::create(ctx, {ptr, i64}, "edax.hot.type");
    std::vector<llvm::Constant*> function_rows, variable_rows, type_rows;
    for (const auto& [f, slot] : slots) {
        function_rows.push_back(llvm::ConstantStruct::get(function_row, {name_constant(mod, "f", f->getName()),
                                                                         llvm::ConstantInt::get(i64, signature_hash(*f)), f, slot}));
    }
    for (const Variable& v : shared_variables) {
        std::uint64_t flags = (at_start.contains(v.g) ? dynamic : 0) | (v.g->isThreadLocal() ? thread : 0);
        variable_rows.push_back(llvm::ConstantStruct::get(variable_row, {name_constant(mod, "v", v.g->getName()),
                                                                         llvm::ConstantInt::get(i64, variable_hash(*v.g)), v.storage,
                                                                         v.cell, llvm::ConstantInt::get(i64, flags)}));
    }
    for (llvm::StructType* st : mod.getIdentifiedStructTypes()) {
        if (st->isOpaque() || !st->hasName() || st->getName().starts_with("edax.hot.")) continue;
        type_rows.push_back(llvm::ConstantStruct::get(type_row, {name_constant(mod, "t", st->getName()),
                                                                 llvm::ConstantInt::get(i64, fnv1a(layout_of(st)))}));
    }
    auto* header = llvm::StructType::get(ctx, {i64, i64, ptr, i64, ptr, i64, ptr});
    llvm::Constant* image = llvm::ConstantStruct::get(header, {
        llvm::ConstantInt::get(i64, image_magic),
        llvm::ConstantInt::get(i64, function_rows.size()), table_of(mod, function_row, function_rows, "__hot.functions"),
        llvm::ConstantInt::get(i64, variable_rows.size()), table_of(mod, variable_row, variable_rows, "__hot.variables"),
        llvm::ConstantInt::get(i64, type_rows.size()), table_of(mod, type_row, type_rows, "__hot.types"),
    });
    auto* table = new llvm::GlobalVariable(mod, header, true, llvm::GlobalValue::ExternalLinkage, image, "edax_hot_image");

    // Each image binds to its own code.
    for (llvm::GlobalValue& gv : mod.global_values()) {
        if (gv.isDeclaration() || gv.hasLocalLinkage() || &gv == main || &gv == table) continue;
        gv.setVisibility(llvm::GlobalValue::HiddenVisibility);
    }
    main->setVisibility(llvm::GlobalValue::DefaultVisibility);
    return true;
}

void fill_hot_runner(llvm::Module& mod) {
    llvm::LLVMContext& ctx  = mod.getContext();
    auto*              i32  = llvm::Type::getInt32Ty(ctx);
    auto*              ptr  = llvm::PointerType::get(ctx, 0);
    auto*              type = llvm::FunctionType::get(i32, {i32, ptr}, false);
    llvm::FunctionCallee image_main = mod.getOrInsertFunction("edax_hot_main", type);
    auto*              main = llvm::Function::Create(type, llvm::GlobalValue::ExternalLinkage, "main", &mod);
    llvm::IRBuilder<>  b(llvm::BasicBlock::Create(ctx, "entry", main));
    b.CreateRet(b.CreateCall(image_main, {main->getArg(0), main->getArg(1)}));
}

} // namespace edax
