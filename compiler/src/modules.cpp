#include "edax/modules.hpp"

#include "edax/ast_printer.hpp"
#include "edax/graphics_registry.hpp"
#include "edax/jobs.hpp"
#include "edax/lexer.hpp"
#include "edax/parser.hpp"
#include "edax/std_library.hpp"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <numeric>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <unistd.h>
#include <system_error>

namespace edax {

namespace fs = std::filesystem;

namespace {

std::string display_path(const fs::path& p) {
    fs::path shown = p.lexically_normal();
    if (shown.is_absolute()) {   // module roots are absolute: shown from the working directory when inside it
        std::error_code ec;
        fs::path rel = shown.lexically_relative(fs::current_path(ec));
        if (!ec && !rel.empty() && !rel.generic_string().starts_with("..")) shown = rel;
    }
    std::string s = shown.generic_string();
    return s.empty() ? "." : s;
}

bool is_file(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

std::string root_or_default(const std::string& entry, const std::string& root) {
    if (!root.empty()) {
        return root;
    }
    fs::path parent = fs::path(entry).parent_path();
    return parent.empty() ? "." : parent.generic_string();
}

class Loader {
public:
    Loader(std::string root, SourceManager& sources, DiagnosticEngine& diags, std::vector<std::string> extra_roots = {},
           std::shared_ptr<const ModuleContext> modules = nullptr)
        : root_(std::move(root)), extra_roots_(std::move(extra_roots)), sources_(sources), diags_(diags), own_(std::move(modules)) {
        if (!own_) {
            auto own  = std::make_shared<ModuleContext>();
            own->root = root_;
            own_      = own;
        }
    }

    bool hot_reload_ = false;   // LoadOptions::hot_reload
    // program_names: whether a trigger is in the program's text, kept while its loaded files stay the same.
    mutable std::map<std::string, bool, std::less<>> named_;
    mutable std::size_t named_for_ = 0;

    sema::Program run(const std::string& entry, const std::string& build_script = {}, const std::vector<std::string>& extra = {}) {
        fs::path    entry_path(entry);
        std::string name = module_name_for(entry, own_->root);
        auto        module = std::make_unique<sema::Module>();
        module->name       = name;

        fs::path header = entry_path, source = entry_path;
        header.replace_extension(".edh");
        source.replace_extension(".ed");
        if (entry_path.extension() == ".edh" || is_file(header)) {
            load_file(*module, header, /*is_header=*/true);
        }
        if (entry_path.extension() == ".ed" || is_file(source)) {
            load_file(*module, source, /*is_header=*/false);
        }

        sema::Module* raw = module.get();
        program_.modules.emplace(name, std::move(module));
        program_.entry = raw;
        context_of_[raw] = own_;
        remember_file(name, header, source);
        state_[name]   = State::visiting;
        stack_.push_back(name);
        process_imports(*raw);
        stack_.pop_back();
        state_[name] = State::done;
        if (!build_script.empty() && !program_.modules.count("build")) {
            auto script  = std::make_unique<sema::Module>();
            script->name = "build";
            load_file(*script, fs::path(build_script), /*is_header=*/false);
            sema::Module* s = script.get();
            auto project  = std::make_shared<ModuleContext>();
            project->root = root_;
            context_of_[s] = project;   // build.ed names modules from the project's folder
            program_.modules.emplace("build", std::move(script));
            state_["build"] = State::visiting;
            stack_.push_back("build");
            process_imports(*s);
            stack_.pop_back();
            state_["build"] = State::done;
        }
        for (const std::string& file : extra) {
            std::string extra_name = module_name_for(file, root_);
            if (program_.modules.count(extra_name)) continue;
            auto extra_module  = std::make_unique<sema::Module>();
            extra_module->name = extra_name;
            load_file(*extra_module, fs::path(file), /*is_header=*/false);
            sema::Module* e = extra_module.get();
            auto project  = std::make_shared<ModuleContext>();
            project->root = root_;
            context_of_[e] = project;
            program_.modules.emplace(extra_name, std::move(extra_module));
            state_[extra_name] = State::visiting;
            stack_.push_back(extra_name);
            process_imports(*e);
            stack_.pop_back();
            state_[extra_name] = State::done;
        }
        load_named_std();
        return std::move(program_);
    }

private:
    enum class State { visiting, done };

    void load_file(sema::Module& module, const fs::path& path, bool is_header) {
        std::string           reason;
        std::optional<FileId> id = sources_.load(display_path(path), reason);
        if (!id) {
            return;   // the driver already checked the entry file; imports are checked before
        }
        parse_into(module, *id, is_header);
    }

    struct Parsed {
        std::vector<Token> tokens;
        sema::ModuleFile   file;
    };

    Parsed parse_file(FileId id, DiagnosticEngine& diags) const {
        const SourceFile& source = sources_.file(id);
        Parsed            out;
        out.file.id       = id;
        out.file.ast.file = id;
        std::size_t errors_before = diags.error_count();
        out.tokens = tokenize(source, id, diags);
        if (diags.error_count() == errors_before) {
            // The library's bodies wait for their first use (parse_library): most of it is unused.
            bool library = source.path().starts_with("<std>/");
            out.file.ast = library ? parse_library(source, id, out.tokens, diags) : parse(source, id, out.tokens, diags);
        }
        return out;
    }

    void keep(sema::Module& module, Parsed parsed, bool is_header) {
        program_.file_tokens[parsed.file.id] = std::move(parsed.tokens);
        (is_header ? module.header : module.source) = std::move(parsed.file);
    }

    void parse_into(sema::Module& module, FileId id, bool is_header) { keep(module, parse_file(id, diags_), is_header); }

    static std::vector<const ast::ImportDecl*> imports_of(const std::optional<sema::ModuleFile>& file) {
        std::vector<const ast::ImportDecl*> out;
        if (file) {
            for (const ast::DeclPtr& d : file->ast.decls) {
                if (d->kind == ast::DeclKind::import) {
                    out.push_back(&d->as<ast::ImportDecl>());
                }
            }
        }
        return out;
    }

    void process_imports(sema::Module& module) {
        for (int pass = 0; pass < 2; ++pass) {
            bool header = pass == 0;
            for (const ast::ImportDecl* imp : imports_of(header ? module.header : module.source)) {
                std::string name = ast::to_string(imp->path);
                if (imp->path.segments.front().name == "std") {
                    (header ? module.header_imports_std : module.source_imports_std) = true;
                    load_std();
                    continue;
                }
                if (name == module.name) {
                    diags_.report(DiagCode::E3004, imp->span,
                                  std::format("module '{}' imports itself", name), "remove this import")
                        .notes.push_back(Note{"a .ed file sees its own .edh automatically", std::nullopt});
                    continue;
                }
                if (sema::Module* target = load_module(name, *imp, context_for(module))) {
                    (header ? module.header_imports : module.source_imports).push_back(target);
                }
            }
        }
    }

    // Standard library modules that are loaded only when the program names them: checking them
    // costs time, and a program that never names them can't be affected by them (spec 31:
    // std::log). Returns the name a program's text must contain, or an empty view for the
    // modules every `import std;` loads. `std::windowing` and its parts (std::windowing::x11, ...)
    // all load together when a file names `std::windowing`.
    // std::graphics comes with std::windowing, which uses it (std modules' own text doesn't count
    // as naming a module).
    static std::vector<std::string_view> on_demand_triggers(std::string_view name) {
        if (name == "std::log") return {name, "std::ui::debug", "std::event", "std::ecs::edit", "std::settings", "std::graph::editor"};   // std::event logs unclaimed requests
        // The Vulkan helpers make devices for windows, so naming Vulkan brings the windows too.
        if (name == "std::windowing" || name.starts_with("std::windowing::")) return {"std::windowing", "std::graphics::vulkan"};
        if (name == "std::graphics") return {"std::graphics", "std::windowing"};
        if (name == "std::graphics::opengl") return {name};
        // The Vulkan helpers (memory, device, resources, frames, descriptors, pipelines) come with
        // the generated module: a program that names Vulkan gets both.
        if (name == "std::graphics::vulkan" || name.starts_with("std::graphics::vulkan::")) return {"std::graphics::vulkan"};
        // The render graph's core; its Vulkan backend only for programs that also name Vulkan
        // (see wanted()).
        if (name == "std::graphics::graph" || name == "std::graphics::graph::vulkan") return {"std::graphics::graph"};
        // Shaders compiled as steps of build.ed.
        if (name == "std::build::shaders") return {name};
        // SPIR-V reflection and the checks of shaders against the program's structs.
        if (name == "std::graphics::spirv") return {name, "std::graphics::shaders"};
        // Shaders compiled at run time (libshaderc).
        if (name == "std::graphics::shaders") return {name};
        // GPU data layouts from structs; the Vulkan helpers describe vertex streams with them.
        if (name == "std::graphics::layout") return {"std::graphics::layout", "std::graphics::vulkan", "std::graphics::spirv", "std::graphics::shaders"};
        // std::ui and the modules it builds on; its OpenGL renderer only for programs that also
        // name OpenGL (see ui_opengl_named).
        if (name == "std::ui" || name == "std::ui::opengl" || name == "std::ui::platform") return {"std::ui", "std::settings", "std::graph::"};
        // The plots, the debug tools and docking are built on std::ui::immediate; the debug tools use plots and
        // std::log (log_view is a log sink).
        if (name == "std::ui::immediate" || name == "std::ui::routing") return {"std::ui::immediate", "std::ui::plot", "std::ui::debug", "std::ui::dock", "std::ui::styled", "std::ui::profiler", "std::ui::audio", "std::settings", "std::ui::files", "std::graph::editor"};
        if (name == "std::ui::plot") return {"std::ui::plot", "std::ui::debug"};
        if (name == "std::ui::debug") return {"std::ui::debug"};
        if (name == "std::ui::dock") return {"std::ui::dock"};
        // The technical look (settings, skin, widgets), for programs that name it.
        if (name == "std::ui::styled") return {"std::ui::styled", "std::graph::editor"};
        // std::ui on the screen (a window that shows draw lists), for programs that name it, also
        // through `namespace ui = std::ui;`.
        if (name == "std::ui::display") return {"std::ui::display", "ui::display::"};
        // std::ui drawn with Vulkan, for programs that name it, also through `namespace ui = std::ui;`.
        if (name == "std::ui::vulkan") return {"std::ui::vulkan", "ui::vulkan::"};
        // The node editor, for programs that name it.
        if (name == "std::ui::nodes") return {"std::ui::nodes", "std::graph::editor"};
        // The retained widgets (trees, designs), for programs that name them, also through `namespace ui = std::ui;`.
        if (name == "std::ui::retained") return {"std::ui::retained", "ui::retained::"};
        // The sound widgets (meters, waveforms), for programs that name them; they bring std::audio.
        if (name == "std::ui::audio") return {"std::ui::audio"};
        // std::geometry (mesh bounds and statistics) is built on std::math: naming it brings both.
        if (name == "std::math") return {name, "std::ui", "std::geometry", "std::audio", "std::ui::audio", "std::settings", "std::graph::", "std::modeling"};
        if (name == "std::image") return {name, "std::ui", "std::settings", "std::graph::", "std::modeling"};
        if (name == "std::text::font") return {name, "std::ui", "std::settings", "std::graph::"};
        if (name == "std::geometry") return {name};
        // Easing curves, noise and packed formats, for programs that name std::math (std::ui alone doesn't need them).
        if (name == "std::math::ease") return {"std::math", "std::ui::retained", "ui::retained::"};   // the widgets' animations
        if (name == "std::math::noise" || name == "std::math::pack") return {"std::math"};
        // Readers of small text formats (the scanner, values, blocks); the modules built on them bring it.
        if (name == "std::text::scan") {
            return {"std::text::scanner", "std::text::problem", "std::text::value", "std::text::block", "std::text::entry", "std::text::read_blocks",
                    "std::text::write_blocks", "std::text::uncommented", "std::text::quoted", "std::text::unquoted", "std::text::words",
                    "std::text::is_word", "std::text::is_number_start", "std::graph::", "std::ui::retained", "ui::retained::",
                    "std::serialize::yaml", "std::serialize::binary", "std::yaml"};
        }
        // Where each thread's pass goes (lanes of named parts), for programs that name it.
        if (name == "std::timing") return {"std::timing"};
        // Node graphs: documents, expressions, node libraries and runners. "std::graph::" with its colons: "std::graph"
        // alone is how "std::graphics" starts.
        // The modelling kernel (attribute geometry, operations, curves, booleans, distance fields), for programs that
        // name it.
        if (name.starts_with("std::modeling::")) return {"std::modeling"};
        // The graph editor (canvas, details, members) is for tools with std::ui: it loads when it is named, and brings
        // the node editor and the file picker.
        if (name == "std::graph::editor") return {"std::graph::editor"};
        if (name.starts_with("std::graph::") && !name.starts_with("std::graphics")) return {"std::graph::"};
        // A field that picks a file of a folder, for programs that name it or the graph editor.
        if (name == "std::ui::files") return {"std::ui::files", "std::graph::editor"};
        // `key = value` settings files, for programs that name them.
        if (name == "std::config") return {"std::config", "std::settings", "std::graph::editor"};
        // Settings structs kept in a file and shown in settings windows, for programs that name them.
        if (name == "std::settings") return {"std::settings", "std::graph::editor"};
        // Command-line arguments, for programs that name them.
        if (name == "std::args") return {"std::args"};
        // Collecting what std::trace recorded (lanes, statistics, Chrome's format), for programs that
        // name it or the profiler's views.
        if (name == "std::trace::capture") return {name, "std::ui::profiler"};
        // The profiler's views (timeline, statistics) on std::ui::immediate.
        if (name == "std::ui::profiler") return {name};
        // The entity component system, for programs that name it.
        if (name == "std::ecs") return {"std::ecs", "std::graph::", "std::ui::files"};
        // Undo and redo for a world, for programs that name it.
        if (name == "std::ecs::edit") return {"std::ecs::edit"};
        // Values as bytes; std::ecs saves and loads entities with it.
        if (name == "std::archive") return {"std::archive", "std::ecs", "std::asset", "std::settings", "std::graph::", "std::ui::files", "std::serialize", "std::yaml"};
        // Serializers as objects with functions (std::serialize::yaml, std::serialize::binary). What they share (the
        // annotations std::archive honours too) comes with std::archive; each serializer for programs that name it.
        if (name == "std::serialize") return {"std::serialize", "std::yaml", "std::archive", "std::ecs", "std::asset", "std::settings", "std::graph::", "std::ui::files"};
        if (name == "std::serialize::yaml") return {"std::serialize::yaml", "std::yaml", "std::graph::"};
        if (name == "std::serialize::binary") return {"std::serialize::binary"};
        // Assets as files (kinds, handlers, factories, the registry), for programs that name it.
        if (name == "std::asset") return {"std::asset"};
        // Events: the bus, inboxes and the router, for programs that name them.
        if (name == "std::event" || name.starts_with("std::event::")) return {"std::event"};
        // State machines (from data, and over an enum), for programs that name them.
        if (name == "std::fsm") return {"std::fsm"};
        // Starting other programs, for programs that name it.
        // windowing's file dialogs run the desktop's dialog programs, so whatever brings the windows brings it too
        if (name == "std::process") return {"std::process", "std::windowing", "std::graphics::vulkan", "std::hot_reload"};
        // The runtime of hot-reloaded programs: for the programs edaxc builds for hot reload (and
        // programs that name it).
        if (name == "std::hot_reload") return {"std::hot_reload"};
        // Sound: std::audio and its backends (std::audio::alsa) load together when a file names std::audio.
        if (name == "std::audio" || name.starts_with("std::audio::")) return {"std::audio", "std::ui::audio"};
        return {};
    }
    static bool on_demand(std::string_view name) { return !on_demand_triggers(name).empty(); }

    // Whether a file of the program (not of std) contains one of `triggers`. Every std module asks
    // (wanted), several times, and an answer reads all of the program's text: each trigger is
    // looked for once per set of loaded files.
    bool program_names(const std::vector<std::string_view>& triggers) const {
        std::size_t files = 0;
        for (const auto& [mname, mod] : program_.modules) {
            if (mod->project != "std") files += (mod->header ? 1u : 0u) + (mod->source ? 1u : 0u);
        }
        if (files != named_for_) {
            named_.clear();
            named_for_ = files;
        }
        for (std::string_view t : triggers) {
            auto known = named_.find(t);
            if (known == named_.end()) known = named_.emplace(std::string(t), program_text_has(t)).first;
            if (known->second) return true;
        }
        return false;
    }

    bool program_text_has(std::string_view trigger) const {
        for (const auto& [mname, mod] : program_.modules) {
            if (mod->project == "std") continue;
            for (const auto* f : {&mod->header, &mod->source}) {
                if (!*f) continue;
                if (sources_.file((*f)->id).text().find(trigger) != std::string_view::npos) return true;
            }
        }
        return false;
    }

    // std::ui::opengl (the renderer) is loaded for programs that name std::ui and OpenGL
    // (`ui::opengl::renderer` after `namespace ui = std::ui;`), and it brings std::windowing,
    // std::graphics and std::graphics::opengl, which it uses.
    bool ui_opengl_named() const {
        return program_names({"std::ui::opengl", "std::ui::display", "ui::display::"}) || (program_names({"std::ui"}) && program_names({"opengl"}));
    }

    // std::ui::vulkan (the Vulkan renderer and presenter) brings std::windowing, std::graphics and
    // the Vulkan helpers, which it uses.
    bool ui_vulkan_named() const {
        return program_names({"std::ui::vulkan", "ui::vulkan::"});
    }

    bool wanted(std::string_view name) const {
        if (hot_reload_ && (name == "std::hot_reload" || name == "std::process")) return true;
        bool ui_gl = ui_opengl_named();
        bool ui_vk = ui_vulkan_named();
        if (name == "std::ui::opengl") return ui_gl;
        // std::ui::platform (input from a window) for programs that use std::ui with windows.
        if (name == "std::ui::platform") return program_names({"std::ui"}) && (ui_gl || ui_vk || program_names({"std::windowing"}));
        // std::ui::routing (the immediate context as an input layer) when both are used.
        if (name == "std::ui::routing") {
            return program_names({"std::ui::immediate", "std::ui::plot", "std::ui::debug", "std::ui::dock", "std::ui::nodes", "std::ui::styled", "std::ui::profiler", "std::ui::audio"}) && (ui_gl || ui_vk || program_names({"std::windowing"}));
        }
        if (name == "std::graphics::graph::vulkan") return program_names({"std::graphics::graph"}) && program_names({"std::graphics::vulkan"});
        // std::windowing's file dialogs run programs, so std::process comes with the windows.
        if (ui_gl && (name == "std::windowing" || name.starts_with("std::windowing::") || name == "std::graphics" ||
                      name == "std::graphics::opengl" || name == "std::process")) {
            return true;
        }
        // std::ui::vulkan names the Vulkan helpers for the program: what naming std::graphics::vulkan brings.
        if (ui_vk) {
            if (name == "std::graphics") return true;
            for (std::string_view t : on_demand_triggers(name)) {
                if (t == "std::graphics::vulkan") return true;
            }
        }
        return program_names(on_demand_triggers(name));
    }

    // Loads the on-demand std modules that some loaded file names.
    void load_named_std() {
        if (!program_.std_module) return;
        std::vector<const StdModule*> named;
        for (const StdModule& m : std_modules()) {
            if (!on_demand(m.name) || program_.modules.count(std::string(m.name))) continue;
            if (wanted(m.name)) named.push_back(&m);
        }
        // The modules made from the Khronos registries (graphics_registry.cpp), made the first time
        // a program names them.
        for (std::string_view name : {std::string_view("std::graphics::opengl"), std::string_view("std::graphics::vulkan")}) {
            if (program_.modules.count(std::string(name)) || !wanted(name)) continue;
            if (const StdModule* m = generated_std_module(name)) named.push_back(m);
        }
        add_std_modules(named);
    }

    // The generated module of a registry: from the disk cache when this edaxc made it before
    // (reading the XML is most of a graphics program's check), otherwise made and stored there.
    // The module is a function of the embedded registry and of the generator, so the cache key is
    // the registry's text and edaxc's build. EDAX_CACHE_DIR=off turns it off, as for objects.
    static GeneratedStdModule cached_generated_module(bool vulkan) {
        std::string_view xml = std_registry(vulkan ? "vk.xml" : "gl.xml");
        auto generate = [&] { return vulkan ? generate_vulkan_module(xml) : generate_opengl_module(xml); };
        namespace fs = std::filesystem;
        fs::path dir;
        if (const char* own = std::getenv("EDAX_CACHE_DIR"); own && *own) {
            if (std::string_view(own) == "off" || std::string_view(own) == "0") return generate();
            dir = fs::path(own).parent_path() / "modules";   // next to the objects directory
        } else if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
            dir = fs::path(xdg) / "edax" / "modules";
        } else if (const char* home = std::getenv("HOME"); home && *home) {
            dir = fs::path(home) / ".cache" / "edax" / "modules";
        } else {
            return generate();
        }
        std::uint64_t h = 1469598103934665603ull;
        auto mix = [&](std::string_view text) {
            for (char c : text) {
                h ^= static_cast<unsigned char>(c);
                h *= 1099511628211ull;
            }
        };
        mix(xml);
        mix(registry_generator_stamp());
        fs::path file = dir / std::format("{}-{:016x}.edmodule", vulkan ? "vulkan" : "opengl", h);
        if (std::ifstream in(file, std::ios::binary); in) {   // "<header size>\n<header><source>"
            std::size_t header_size = 0;
            in >> header_size;
            in.get();
            std::string all = read_rest(in);
            if (header_size > 0 && header_size <= all.size()) {
                GeneratedStdModule m;
                m.header = all.substr(0, header_size);
                m.source = all.substr(header_size);
                return m;
            }
        }
        GeneratedStdModule m = generate();
        std::error_code ec;
        fs::create_directories(dir, ec);
        fs::path temporary = file;
        temporary += std::format(".tmp{}", static_cast<long>(::getpid()));
        if (std::ofstream out(temporary, std::ios::binary); out) {
            out << m.header.size() << "\n" << m.header << m.source;
        }
        fs::rename(temporary, file, ec);
        if (ec) fs::remove(temporary, ec);
        return m;
    }

    // std::graphics::opengl or ::vulkan, made from its registry once per process. Null (and an
    // error) when the registry can't be read.
    const StdModule* generated_std_module(std::string_view name) {
        struct Made {
            GeneratedStdModule text;
            StdModule          module;
            std::string        error;
        };
        static std::map<std::string, Made, std::less<>> made;
        static std::mutex                                 lock;
        std::lock_guard<std::mutex>                       guard(lock);
        auto it = made.find(name);
        if (it == made.end()) {
            Made m;
            bool vulkan = name == "std::graphics::vulkan";
            try {
                m.text = cached_generated_module(vulkan);
            } catch (const std::exception& e) {
                m.error = e.what();
            }
            it = made.emplace(std::string(name), std::move(m)).first;
            Made& stored = it->second;
            stored.module = StdModule{vulkan ? "std::graphics::vulkan" : "std::graphics::opengl",
                                      vulkan ? "<std>/graphics/vulkan.edh" : "<std>/graphics/opengl.edh", std::string_view(stored.text.header),
                                      vulkan ? "<std>/graphics/vulkan.ed" : "<std>/graphics/opengl.ed", std::string_view(stored.text.source)};
        }
        if (!it->second.error.empty()) {
            diags_.report(DiagCode::E3001, Span{}, std::format("cannot make module '{}': {}", name, it->second.error),
                          "the embedded Khronos registry could not be read");
            return nullptr;
        }
        return &it->second.module;
    }

    // Loads modules of the standard library, whose files are parsed at the same time.
    void add_std_modules(const std::vector<const StdModule*>& wanted_modules) {
        struct File {
            sema::Module*    module;
            FileId           id;
            bool             is_header;
            Parsed           parsed;
            DiagnosticEngine diags;
        };
        std::vector<File> files;
        for (const StdModule* m : wanted_modules) {
            auto module     = std::make_unique<sema::Module>();
            module->name    = std::string(m->name);
            module->project = "std";
            module->header_imports_std = module->source_imports_std = true;   // `std::` names, from every std module
            files.push_back({module.get(), sources_.add_lasting(std::string(m->header_path), m->header_text.get()), true, {}, {}});
            files.push_back({module.get(), sources_.add_lasting(std::string(m->source_path), m->source_text.get()), false, {}, {}});
            if (m->name == "std") program_.std_module = module.get();
            state_[module->name] = State::done;
            program_.modules.emplace(module->name, std::move(module));
        }
        std::vector<std::size_t> largest_first(files.size());
        std::iota(largest_first.begin(), largest_first.end(), std::size_t{0});
        std::ranges::sort(largest_first, std::greater{}, [&](std::size_t i) { return sources_.file(files[i].id).text().size(); });
        std::atomic<std::size_t> next{0};
        jobs::parallel_for(std::min<std::size_t>(files.size(), 8), [&](std::size_t) {
            for (std::size_t i; (i = next.fetch_add(1)) < files.size();) {
                File& f  = files[largest_first[i]];
                f.parsed = parse_file(f.id, f.diags);
            }
        });
        for (File& f : files) {
            for (const Diagnostic& d : f.diags.all()) diags_.add(d);
            keep(*f.module, std::move(f.parsed), f.is_header);
        }
    }

    // The standard library is built into edaxc (library/std/std.edh) and loaded once.
    void load_std() {
        if (program_.std_module) return;
        std::vector<const StdModule*> always;
        for (const StdModule& m : std_modules()) {
            if (!on_demand(m.name)) always.push_back(&m);
        }
        add_std_modules(always);
    }

    std::shared_ptr<const ModuleContext> context_for(const sema::Module& module) const {
        auto it = context_of_.find(&module);
        return it == context_of_.end() ? own_ : it->second;
    }

    // Records the file a module was loaded from, so that another name for the same file finds
    // the same module (a file is one module, whatever it is called).
    void remember_file(const std::string& name, const fs::path& header, const fs::path& source) {
        std::error_code ec;
        fs::path key = fs::weakly_canonical(is_file(header) ? header : source, ec);
        if (!ec) by_file_.emplace(key.generic_string(), name);
    }

    // The name a module gets in this program: as written for the program's own context, with the
    // context's prefix otherwise; made unique when another file already has it.
    std::string unique_name(const std::string& written, const ModuleContext& ctx) const {
        std::string name = ctx.prefix.empty() || &ctx == own_.get() ? written : ctx.prefix + "::" + written;
        if (!program_.modules.count(name)) return name;
        for (int i = 2;; ++i) {
            std::string other = std::format("{}#{}", name, i);
            if (!program_.modules.count(other)) return other;
        }
    }

    sema::Module* cycle_or(const std::string& name, const ast::ImportDecl& imp) {
        auto it = program_.modules.find(name);
        if (state_[name] == State::visiting) {
            std::string chain;
            bool        in_cycle = false;
            for (const std::string& m : stack_) {
                in_cycle = in_cycle || m == name;
                if (in_cycle) {
                    chain += m + " -> ";
                }
            }
            diags_.report(DiagCode::E3002, imp.span, std::format("import cycle: {}{}", chain, name),
                          "this import closes the cycle")
                .notes.push_back(Note{"module imports must form an acyclic graph, counting the "
                                      "imports of both .edh and .ed files",
                                      std::nullopt});
            return nullptr;
        }
        return it->second.get();
    }

    sema::Module* load_module(const std::string& written, const ast::ImportDecl& imp, std::shared_ptr<const ModuleContext> ctx) {
        // Which folder: a mount when the first word names one, the context's root otherwise.
        const std::string&                   first = imp.path.segments.front().name;
        const ModuleMount*                   mount = nullptr;
        for (const ModuleMount& m : ctx->mounts) {
            if (m.name == first) mount = &m;
        }
        fs::path rel;
        for (std::size_t i = mount ? 1 : 0; i < imp.path.segments.size(); ++i) {
            rel /= imp.path.segments[i].name;
        }
        if (mount && rel.empty()) {
            diags_.report(DiagCode::E3001, imp.path.span, std::format("'{}' is a module root, not a module", first),
                          std::format("name a module in it: {}::<folder>::<file>", first))
                .notes.push_back(Note{std::format("'{}' is the folder {} ({})", first, display_path(mount->folder), mount->origin), std::nullopt});
            return nullptr;
        }
        std::shared_ptr<const ModuleContext> file_ctx = mount && mount->context ? mount->context : ctx;
        fs::path base = mount ? fs::path(mount->folder) : fs::path(ctx->root);
        if (mount) {
            // A folder of the context's own root with the mount's name would make the name
            // mean two files.
            fs::path own = fs::path(ctx->root) / first;
            fs::path own_header = own;
            own_header += ".edh";
            std::error_code ec;
            if (fs::is_directory(own, ec) || is_file(own_header)) {
                diags_.report(DiagCode::E3001, imp.path.span, std::format("'{}' is both a mounted module root and a folder of {}", first, display_path(ctx->root)),
                              "ambiguous")
                    .notes.push_back(Note{std::format("the mount '{}' is {} ({}); rename the folder or the mount", first,
                                                      display_path(mount->folder), mount->origin), std::nullopt});
                return nullptr;
            }
        } else {
            // A dependency's module (spec 25), or the C headers a linked C target imports
            // (g.import_c_headers): also for the files of a mounted project, whose library links
            // that C target.
            for (const std::string& extra : extra_roots_) {
                fs::path h = base / rel;
                h += ".edh";
                fs::path e = fs::path(extra) / rel;
                e += ".edh";
                if (!is_file(h) && is_file(e)) base = extra;
            }
        }
        fs::path header = base / rel;
        header += ".edh";
        fs::path source = base / rel;
        source += ".ed";

        // The same file under another name is the same module.
        {
            std::error_code ec;
            fs::path key = fs::weakly_canonical(header, ec);
            if (!ec) {
                if (auto it = by_file_.find(key.generic_string()); it != by_file_.end()) return cycle_or(it->second, imp);
            }
        }
        std::string name = unique_name(written, *ctx);
        if (!is_file(header)) {
            if (is_file(source)) {
                diags_.report(DiagCode::E3003, imp.path.span,
                              std::format("module '{}' has no header and cannot be imported", written),
                              std::format("found {} but no {}", display_path(source), display_path(header)))
                    .notes.push_back(Note{"a .ed without a .edh is a standalone file, like a program's main",
                                          std::nullopt});
            } else {
                Diagnostic& d = diags_.report(DiagCode::E3001, imp.path.span, std::format("cannot find module '{}'", written),
                                              std::format("looked for {}", display_path(header)));
                if (mount) {
                    d.notes.push_back(Note{std::format("'{}' is the folder {} ({})", first, display_path(mount->folder), mount->origin), std::nullopt});
                } else if (!ctx->mounts.empty()) {
                    std::string names;
                    for (const ModuleMount& m : ctx->mounts) names += (names.empty() ? "" : ", ") + m.name;
                    d.notes.push_back(Note{std::format("names start in {}, or with a mounted root: {}", display_path(ctx->root), names), std::nullopt});
                }
            }
            return nullptr;
        }

        auto module     = std::make_unique<sema::Module>();
        module->name    = name;
        module->project = !file_ctx->project.empty() ? file_ctx->project
                        : (mount || ctx != own_ || base == fs::path(ctx->root)) ? std::string()
                        : fs::path(base).lexically_normal().generic_string();
        load_file(*module, header, true);
        if (is_file(source)) {
            load_file(*module, source, false);
        }
        sema::Module* raw = module.get();
        program_.modules.emplace(name, std::move(module));
        context_of_[raw] = file_ctx;
        remember_file(name, header, source);
        state_[name] = State::visiting;
        stack_.push_back(name);
        process_imports(*raw);
        stack_.pop_back();
        state_[name] = State::done;
        return raw;
    }

    std::string                   root_;
    std::vector<std::string>      extra_roots_;
    SourceManager&                sources_;
    DiagnosticEngine&             diags_;
    sema::Program                 program_;
    std::map<std::string, State>  state_;
    std::vector<std::string>      stack_;
    std::shared_ptr<const ModuleContext> own_;
    std::map<const sema::Module*, std::shared_ptr<const ModuleContext>> context_of_;
    // A file (canonical path of its .edh) -> the name of its module.
    std::map<std::string, std::string> by_file_;
};

} // namespace

std::string module_name_for(const std::string& path, const std::string& root) {
    fs::path rel = fs::path(path).lexically_normal().lexically_relative(fs::path(root).lexically_normal());
    if (rel.empty() || rel.generic_string().starts_with("..")) {
        rel = fs::path(path).filename();
    }
    rel.replace_extension();
    std::string name;
    for (const fs::path& part : rel) {
        if (part == ".") {
            continue;
        }
        name += (name.empty() ? "" : "::") + part.string();
    }
    return name;
}

sema::Program load_program(const std::string& entry_path, const LoadOptions& options,
                           SourceManager& sources, DiagnosticEngine& diags) {
    Loader loader(root_or_default(entry_path, options.root), sources, diags, options.extra_roots, options.modules);
    loader.hot_reload_ = options.hot_reload;
    return loader.run(entry_path, options.build_script, options.extra_modules);
}

} // namespace edax
