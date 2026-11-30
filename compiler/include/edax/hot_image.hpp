#pragma once

// Hot reload of programs (dynamic libraries, "Hot reload of programs"): the program's module
// prepared as an image, a shared library that std::hot_reload can load again and again into the
// running process.

#include <string>

namespace llvm {
class Module;
class LLVMContext;
}

namespace edax {

// Turns the module of a program into an image:
// - `main` becomes `edax_hot_main`, which the runner calls;
// - every function starts by jumping to the code in its slot when that isn't the function itself,
//   so the callers of old code (direct calls, function pointers, vtables, closures) reach the
//   newest image;
// - global and thread-local variables are reached through a cell that std::hot_reload points at the
//   first image's storage, so every image shares the program's state;
// - `edax_hot_image` lists the functions (name, signature hash, code, slot), the variables (name,
//   layout hash, storage, cell) and the struct types (name, layout hash) for std::hot_reload;
// - everything else is hidden: each image binds to its own code.
// Returns false (with `error`) when the module has no `main`.
bool prepare_hot_image(llvm::Module& mod, std::string& error);

// The runner's module: `main` calls the image's `edax_hot_main`.
void fill_hot_runner(llvm::Module& mod);

} // namespace edax
