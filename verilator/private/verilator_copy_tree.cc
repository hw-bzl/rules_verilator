/**
 * @file verilator_copy_tree.cc
 * @brief Materializes Verilator-generated C++ compilation units and headers.
 *
 * Bazel's `CppCompileActionTemplate` compiles every `.cpp` file placed in the
 * `srcs` TreeArtifact (`src_output`) as an independent translation unit, while
 * treating `.inc` files in `src_output` as private textual headers
 * (`_CC_TEXTUAL_INCLUDE`) that can be `#include`d without exposing
 * implementation files in `hdr_output` (`public_hdrs`).
 *
 * Using `<prefix>_classes.mk`, two orthogonal mechanisms compose cleanly:
 *   1. Unity Build (`VM_PARALLEL_BUILDS = 0` and `allow_unity_build = true`):
 *      Emits `<prefix>__ALL.cpp` containing `#include "<unit>.cpp.inc"` and
 *      marks non-standalone `classes.mk` units to be emitted with a `.inc`
 *      suffix in `src_output`, preserving native C preprocessor semantics
 *      (`__FILE__`, `__LINE__`, `__INCLUDE_LEVEL__`).
 *   2. Output Grouping (`--output-groups`, independent of `VM_PARALLEL_BUILDS`):
 *      Rewrites Verilator's group wrapper files (`.cpp` in parallel mode, or
 *      `.cpp.inc` when combined with Unity Build) to `#include "<unit>.cpp.inc"`
 *      and marks grouped units as `.cpp.inc` so they are never compiled twice.
 *   3. Separate Per-File Compilation (`VM_PARALLEL_BUILDS = 1` without groups,
 *      or `allow_unity_build = false`):
 *      Copies each `.cpp` file directly into `src_output`.
 */

#include "verilator/private/verilator_copy_tree.h"

#include <sys/stat.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "verilator/private/classes_mk.h"

#ifdef _WIN32
#include <direct.h>
#define mkdir(dir, mode) _mkdir(dir)
#else
#include <unistd.h>
#endif

namespace verilator {
namespace copy_tree {
namespace {

std::string file_name(const std::string& path) {
    const size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return "";
    }
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::string cpp_extension(const std::string& name) {
    static const char* const kExts[] = {".cpp", ".cc", ".cxx", ".c++"};
    for (const char* ext : kExts) {
        const size_t len = std::strlen(ext);
        if (name.size() > len &&
            name.compare(name.size() - len, len, ext) == 0) {
            return ext;
        }
    }
    return "";
}

bool is_cpp_source(const std::string& name) {
    return !cpp_extension(name).empty();
}

std::string strip_cpp_ext(const std::string& name) {
    const std::string ext = cpp_extension(name);
    return ext.empty() ? name : name.substr(0, name.size() - ext.size());
}

// Keep translation units that may define unprefixed global symbols (`main()`
// from `--main`, `extern "C"` wrappers from DPI exports) as standalone `.cpp`
// archive members so static linking resolves them on demand.
bool is_standalone_stem(const std::string& prefix, const std::string& stem) {
    return stem == prefix + "__main" || stem == prefix + "__Dpi";
}

bool create_directory(const std::string& path, std::ostream& err) {
    if (mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) {
        err << "Error creating directory: " << path << "\n";
        return false;
    }
    return true;
}

bool copy_file(const std::string& src, const std::string& dest,
               std::ostream& err) {
    std::ifstream in(src, std::ios::binary);
    if (!in) {
        err << "Error opening input file: " << src << "\n";
        return false;
    }
    std::ofstream out(dest, std::ios::binary);
    if (!out) {
        err << "Error opening output file: " << dest << "\n";
        return false;
    }
    char buf[8192];
    while (in) {
        in.read(buf, sizeof(buf));
        if (in.gcount() > 0) {
            out.write(buf, in.gcount());
        }
    }
    if (in.bad() || !out) {
        err << "Error copying " << src << " to " << dest << "\n";
        return false;
    }
    return true;
}

// Matches `#include "<target>.cpp"` lines emitted by Verilator's
// `--output-groups` wrapper files (e.g. `<prefix>_vm_classes_0.cpp`), ignoring
// normal `.h` header includes.
bool parse_cpp_include_line(const std::string& line,
                            std::string* included_name) {
    const std::string s = trim(line);
    const std::string kPrefix = "#include \"";
    if (s.size() <= kPrefix.size() + 1 ||
        s.compare(0, kPrefix.size(), kPrefix) != 0 || s.back() != '"') {
        return false;
    }
    const std::string target =
        s.substr(kPrefix.size(), s.size() - kPrefix.size() - 1);
    if (target.find('"') != std::string::npos || !is_cpp_source(target)) {
        return false;
    }
    *included_name = file_name(target);
    return true;
}

// Inspects a `classes.mk`-listed `.cpp` file to see if it is an
// `--output-groups` wrapper (`// ...` comments followed by `#include "*.cpp"`).
//
// - If so, writes a rewritten wrapper to `dest_path` using `.cpp.inc` includes,
//   records grouped targets in `as_inc`, and sets `*rewrote = true`.
//   Standalone stems (`__main`, `__Dpi`) are omitted from the wrapper so they
//   still compile as independent archive members.
// - For ordinary `.cpp` files (which start with `#include "<prefix>__pch.h"`),
//   short-circuits on the first non-comment line and leaves `*rewrote = false`.
bool try_rewrite_group_wrapper(
    const std::string& src_path, const std::string& dest_path,
    const std::string& prefix,
    const std::map<std::string, std::string>& cpp_by_name,
    const std::set<std::string>& listed_cpps,
    std::set<std::string>* seen_grouped, std::set<std::string>* as_inc,
    bool* rewrote, std::ostream& err) {
    *rewrote = false;
    std::ifstream in(src_path, std::ios::binary);
    if (!in) {
        err << "Error opening input file: " << src_path << "\n";
        return false;
    }

    std::string rewritten_body;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::string inc_name;
        if (parse_cpp_include_line(line, &inc_name)) {
            if (cpp_by_name.find(inc_name) == cpp_by_name.end()) {
                err << src_path << ": includes missing source " << inc_name
                    << "\n";
                return false;
            }
            if (listed_cpps.count(inc_name) != 0 ||
                !seen_grouped->insert(inc_name).second) {
                err << src_path << ": duplicate compilation of " << inc_name
                    << "\n";
                return false;
            }
            *rewrote = true;
            if (!is_standalone_stem(prefix, strip_cpp_ext(inc_name))) {
                as_inc->insert(inc_name);
                rewritten_body += "#include \"" + inc_name + ".inc\"\n";
            }
            continue;
        }

        const std::string stripped = trim(line);
        if (!*rewrote && !stripped.empty() &&
            stripped.compare(0, 2, "//") != 0) {
            return true;
        }
        rewritten_body += line + "\n";
    }
    if (in.bad()) {
        err << "Error reading " << src_path << "\n";
        return false;
    }
    if (!*rewrote) {
        return true;
    }

    std::ofstream out(dest_path, std::ios::binary);
    if (!out) {
        err << "Error opening output file: " << dest_path << "\n";
        return false;
    }
    out << rewritten_body;
    if (!out) {
        err << "Error writing " << dest_path << "\n";
        return false;
    }
    return true;
}

bool parse_args(int argc, const char* const* argv, Options* options,
                std::ostream& err) {
    if (argc < 3) {
        err << "Usage: " << (argc > 0 ? argv[0] : "verilator_copy_tree")
            << " --src_output=<src_dir> --hdr_output=<hdr_dir>"
               " [--src=<file> ...] [--hdr=<file> ...] [--classes=<classes.mk>]"
               " [--allow_unity_build=0|1]\n";
        return false;
    }

    *options = Options{};
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const size_t pos = arg.find('=');
        if (pos == std::string::npos) {
            err << "Unexpected argument: " << arg << "\n";
            return false;
        }
        const std::string key = arg.substr(0, pos);
        const std::string value = arg.substr(pos + 1);
        if (key == "--src_output") {
            options->src_output = value;
        } else if (key == "--hdr_output") {
            options->hdr_output = value;
        } else if (key == "--src") {
            options->srcs.push_back(value);
        } else if (key == "--hdr") {
            options->hdrs.push_back(value);
        } else if (key == "--classes") {
            options->classes_mks.push_back(value);
        } else if (key == "--allow_unity_build") {
            if (value == "1" || value == "true") {
                options->allow_unity_build = true;
            } else if (value == "0" || value == "false") {
                options->allow_unity_build = false;
            } else {
                err << "Invalid --allow_unity_build value: " << value << "\n";
                return false;
            }
        } else {
            err << "Unexpected argument: " << arg << "\n";
            return false;
        }
    }

    if (options->src_output.empty() || options->hdr_output.empty()) {
        err << "Both --src_output and --hdr_output must be specified.\n";
        return false;
    }
    if (options->classes_mks.size() > 1) {
        err << "Expected at most one --classes, got "
            << options->classes_mks.size() << "\n";
        return false;
    }
    return true;
}

}  // namespace

bool execute(const Options& options, std::ostream& err) {
    if (!create_directory(options.src_output, err) ||
        !create_directory(options.hdr_output, err)) {
        return false;
    }

    for (const std::string& hdr : options.hdrs) {
        if (!copy_file(hdr, options.hdr_output + "/" + file_name(hdr), err)) {
            return false;
        }
    }

    if (options.classes_mks.empty()) {
        // Legacy fallback when no `_classes.mk` manifest is provided: copy all
        // input sources verbatim as standalone compilation units.
        for (const std::string& src : options.srcs) {
            if (!copy_file(src, options.src_output + "/" + file_name(src),
                           err)) {
                return false;
            }
        }
        return true;
    }

    // Partition `srcs` into C++ compilation candidates (`cpp_by_name`) and
    // auxiliary files (`non_cpp_names`, such as internal `.h` headers placed in
    // `src_output` for quoted `#include` lookup), copying auxiliary files now.
    std::map<std::string, std::string> cpp_by_name;
    std::set<std::string> non_cpp_names;
    for (const std::string& src : options.srcs) {
        const std::string name = file_name(src);
        if (is_cpp_source(name)) {
            if (!cpp_by_name.emplace(name, src).second) {
                err << "Duplicate C++ source filename: " << name << "\n";
                return false;
            }
        } else {
            if (!non_cpp_names.insert(name).second) {
                err << "Duplicate source filename: " << name << "\n";
                return false;
            }
            if (!copy_file(src, options.src_output + "/" + name, err)) {
                return false;
            }
        }
    }

    ClassesMkPlan plan;
    if (!parse_classes_mk(options.classes_mks[0], &plan, err)) {
        return false;
    }

    // Verify every stem declared in `classes.mk` exists in Verilator's output.
    std::set<std::string> listed_cpps;
    for (const std::string& stem : plan.classes) {
        const std::string name = stem + ".cpp";
        if (cpp_by_name.find(name) == cpp_by_name.end()) {
            err << options.classes_mks[0] << ": lists " << stem
                << " without matching " << name << "\n";
            return false;
        }
        listed_cpps.insert(name);
    }

    // `as_inc` marks `.cpp` inputs that are textually included (by `__ALL.cpp`
    // and/or `--output-groups` wrappers) and must therefore be emitted with a
    // `.inc` suffix. `rewritten` marks group wrappers already written out.
    // All remaining `.cpp` inputs (including `__main`, `__Dpi`, and unlisted
    // `--lib-create` / `--protect-lib` wrappers) copy out as standalone `.cpp`.
    std::set<std::string> as_inc;
    std::set<std::string> rewritten;

    // Stage 1 (Unity Build): When `VM_PARALLEL_BUILDS = 0` and allowed,
    // synthesize `<prefix>__ALL.cpp` matching `verilator_includer` so Bazel
    // compiles a single translation unit for the model core.
    if (!plan.parallel_builds && options.allow_unity_build) {
        std::vector<std::string> unity_cpps;
        for (const std::string& stem : plan.classes) {
            if (!is_standalone_stem(plan.prefix, stem)) {
                unity_cpps.push_back(stem + ".cpp");
            }
        }
        if (!unity_cpps.empty()) {
            const std::string all_name = plan.prefix + "__ALL.cpp";
            if (cpp_by_name.count(all_name) != 0 ||
                non_cpp_names.count(all_name) != 0) {
                err << all_name
                    << " collides with an existing generated source\n";
                return false;
            }
            const std::string all_path = options.src_output + "/" + all_name;
            std::ofstream out(all_path, std::ios::binary);
            if (!out) {
                err << "Error opening output file: " << all_path << "\n";
                return false;
            }
            out << "// DESCRIPTION: Generated by verilator_includer via "
                   "makefile\n"
                << "#define VL_INCLUDE_OPT include\n";
            for (const std::string& name : unity_cpps) {
                as_inc.insert(name);
                out << "#include \"" << name << ".inc\"\n";
            }
            if (!out) {
                err << "Error writing " << all_path << "\n";
                return false;
            }
        }
    }

    // Stage 2 (Output Grouping): Orthogonal to Unity Build — Verilator emits
    // `--output-groups` `#include` wrappers whenever `outputGroups() > 0`,
    // regardless of `VM_PARALLEL_BUILDS`. Scan listed `.cpp` files whenever
    // unlisted `.cpp` files exist (`cpp_by_name.size() > listed_cpps.size()`).
    if (cpp_by_name.size() > listed_cpps.size()) {
        std::set<std::string> seen_grouped;
        for (const std::string& stem : plan.classes) {
            if (is_standalone_stem(plan.prefix, stem)) {
                continue;
            }
            const std::string name = stem + ".cpp";
            // In Unity mode, the group wrapper itself is included by
            // `<prefix>__ALL.cpp` as `<name>.inc`; otherwise it stays `<name>`.
            const std::string wrapper_out =
                as_inc.count(name) != 0 ? (name + ".inc") : name;
            if (non_cpp_names.count(wrapper_out) != 0) {
                err << wrapper_out
                    << " collides with an existing input file\n";
                return false;
            }
            bool rewrote = false;
            if (!try_rewrite_group_wrapper(
                    cpp_by_name.at(name),
                    options.src_output + "/" + wrapper_out, plan.prefix,
                    cpp_by_name, listed_cpps, &seen_grouped, &as_inc, &rewrote,
                    err)) {
                return false;
            }
            if (rewrote) {
                rewritten.insert(name);
            }
        }
    }

    // Materialize every remaining `.cpp` file once into `src_output`, either as
    // a `.cpp.inc` textual include or as a standalone `.cpp` translation unit.
    for (const auto& entry : cpp_by_name) {
        const std::string& name = entry.first;
        if (rewritten.count(name) != 0) {
            continue;
        }
        const std::string out_name =
            as_inc.count(name) != 0 ? (name + ".inc") : name;
        if (non_cpp_names.count(out_name) != 0) {
            err << out_name << " collides with an existing input file\n";
            return false;
        }
        if (!copy_file(entry.second, options.src_output + "/" + out_name,
                       err)) {
            return false;
        }
    }

    return true;
}

int run(int argc, const char* const* argv, std::ostream& err) {
    Options options;
    if (!parse_args(argc, argv, &options, err)) {
        return 1;
    }
    return execute(options, err) ? 0 : 1;
}

}  // namespace copy_tree
}  // namespace verilator
