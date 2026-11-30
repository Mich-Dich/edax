#pragma once
// Module loading (spec 09): finds the header/source of the entry file, follows every `import`
// to `<root>/<a>/<b>.edh`, lexes and parses each file once, and rejects import cycles.
//
//   import geometry;          -> <root>/geometry.edh  (+ geometry.ed if present)
//   import shapes::circle;    -> <root>/shapes/circle.edh
//   import std; import std::x -> the standard library, built into edaxc (library/std/std.edh),
//                                loaded once as module "std". `std::` names it does not declare
//                                yet are accepted unchecked (the compiler knows them itself)

#include "edax/diagnostics.hpp"
#include "edax/symbols.hpp"

#include <memory>
#include <string>
#include <vector>

namespace edax {

// Where a program's imports are looked for (build-system.md, "Module roots"): a folder that
// unprefixed names start in, and named mounts whose first word picks another folder. Files found
// through a mount are resolved with the mount's own context (the project that exported them),
// so their own imports keep working.
struct ModuleContext;

struct ModuleMount {
    std::string name;     // the first word of the imports it serves: `engine` in engine::a::b
    std::string folder;   // the folder engine::a::b is found in (as a/b.edh)
    std::shared_ptr<const ModuleContext> context;   // the files' own context; null = the importer's
    std::string origin;   // where it was declared, for messages ("core/build.ed:14")
};

struct ModuleContext {
    std::string              root;      // unprefixed names start here
    std::string              project;   // "" for the program's own project, else the exporter's folder
    std::string              prefix;    // how module names of this context are shown ("engine")
    std::vector<ModuleMount> mounts;
};

struct LoadOptions {
    std::string root;   // project root; empty = the entry file's directory
    // build.ed, loaded as module `build` next to the entry: its mode classes are what
    // `--mode=` and `run_time(build::profile)` name (spec 24, open question 31).
    std::string build_script;
    // More directories to find imported modules in, after `root`: the roots of dependencies
    // whose libraries a target links (spec 25).
    std::vector<std::string> extra_roots;
    // More files loaded as modules of their own (named by their path), imported by nobody: the
    // package descriptions next to build.ed (packages/*.ed).
    std::vector<std::string> extra_modules;
    // The program is built for hot reload: std::hot_reload (its runtime) is loaded.
    bool hot_reload = false;
    // Where the program's own imports are looked for; null: `root` without mounts.
    std::shared_ptr<const ModuleContext> modules;
};

// Loads the entry module and its imports. Lexer, parser and import errors go to `diags`; the
// returned program contains whatever could be loaded.
sema::Program load_program(const std::string& entry_path, const LoadOptions& options,
                           SourceManager& sources, DiagnosticEngine& diags);

// "shapes/circle.edh" relative to the root -> "shapes::circle".
std::string module_name_for(const std::string& path, const std::string& root);

} // namespace edax
