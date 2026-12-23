#pragma once

#include "llvm/IR/PassManager.h"

namespace edax {

// A loop over structs of equal numbers that does the same with each of them (`p.x += v.x * dt; p.y += v.y * dt;
// p.z += v.z * dt;` over arrays of vec3) becomes a loop over the numbers. LLVM's vectorizer sees a stride of three
// there and sorts x, y and z into vectors of their own and back, which without AVX2 costs more shuffles than it saves
// arithmetic; over the plain numbers there is nothing to sort. Runs where the vectorizer starts.
//
// The loop must be one block that counts up and does nothing but fill structs of K numbers from other structs of K
// numbers (and values that don't change in the loop): K stores to neighbouring numbers per group, each made by the
// same operations on the same place of the inputs. Numbers of one round are then written in another order than before,
// which can only be seen when an input overlaps an output shifted by less than one struct: the alias rules have to
// exclude that, or the two have to be the same struct.
void add_flatten_lanes(llvm::FunctionPassManager& fpm);

} // namespace edax
