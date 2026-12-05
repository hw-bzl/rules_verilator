/**
 * @file classes_mk.cc
 * @brief Parser for Verilator-generated `<prefix>_classes.mk` manifests.
 */

#include "verilator/private/classes_mk.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <ostream>
#include <set>
#include <sstream>

namespace verilator {
namespace copy_tree {
namespace {

constexpr const char* kClassesMkSuffix = "_classes.mk";
constexpr const char* kParallelBuildsVar = "VM_PARALLEL_BUILDS";

// Order matches `verilated.mk` (`VM_FAST` followed by `VM_SLOW`) so Unity
// Builds include fast-path implementation units before slow initialization
// and symbol-table units.
constexpr const char* kClassListVars[] = {
    "VM_CLASSES_FAST",
    "VM_SUPPORT_FAST",
    "VM_CLASSES_SLOW",
    "VM_SUPPORT_SLOW",
};
constexpr size_t kNumClassLists =
    sizeof(kClassListVars) / sizeof(kClassListVars[0]);

std::string base_name(const std::string& path) {
    const size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

bool is_ident_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_';
}

bool is_valid_ident(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), is_ident_char);
}

// Strips an unescaped Make `#` comment from a single physical line.
void strip_make_comment(std::string* line) {
    for (size_t i = 0; i < line->size(); ++i) {
        if ((*line)[i] == '#' && (i == 0 || (*line)[i - 1] != '\\')) {
            line->erase(i);
            return;
        }
    }
}

int find_class_list_index(const std::string& var) {
    for (size_t i = 0; i < kNumClassLists; ++i) {
        if (var == kClassListVars[i]) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Parses a single logical Makefile statement (after `\` line continuations
// have been joined). Only simple variable assignments without Make
// conditionals, `include` directives, or `$(...)` expansions are accepted, so
// unexpected Make constructs fail loudly instead of silently dropping sources.
bool parse_statement(const std::string& path, const std::string& statement,
                     ClassesMkPlan* plan, bool* has_parallel_builds,
                     bool has_list[kNumClassLists],
                     std::vector<std::string> lists[kNumClassLists],
                     std::set<std::string>* seen_classes, std::ostream& err) {
    const size_t first = statement.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return true;
    }

    size_t pos = first;
    while (pos < statement.size() && is_ident_char(statement[pos])) {
        ++pos;
    }
    const std::string var = statement.substr(first, pos - first);
    pos = statement.find_first_not_of(" \t", pos);
    if (var.empty() || pos == std::string::npos) {
        err << path << ": unsupported statement: " << statement << "\n";
        return false;
    }

    std::string op;
    if (statement.compare(pos, 2, "+=") == 0 ||
        statement.compare(pos, 2, ":=") == 0 ||
        statement.compare(pos, 2, "?=") == 0) {
        op = statement.substr(pos, 2);
        pos += 2;
    } else if (statement[pos] == '=' &&
               (pos + 1 == statement.size() || statement[pos + 1] != '=')) {
        op = "=";
        pos += 1;
    } else {
        err << path << ": unsupported statement: " << statement << "\n";
        return false;
    }

    std::istringstream iss(statement.substr(pos));
    std::vector<std::string> tokens;
    for (std::string tok; iss >> tok;) {
        if (tok.find('$') != std::string::npos) {
            err << path << ": unsupported macro expansion: " << statement
                << "\n";
            return false;
        }
        tokens.push_back(tok);
    }

    if (var == kParallelBuildsVar) {
        if (op != "=" || *has_parallel_builds || tokens.size() != 1 ||
            (tokens[0] != "0" && tokens[0] != "1")) {
            err << path << ": invalid " << kParallelBuildsVar
                << " declaration: " << statement << "\n";
            return false;
        }
        plan->parallel_builds = (tokens[0] == "1");
        *has_parallel_builds = true;
        return true;
    }

    const int list_idx = find_class_list_index(var);
    if (list_idx < 0) {
        // Tolerate unrelated metadata declarations (e.g. VM_C11, VM_DPI,
        // VM_GLOBAL_FAST) so new Verilator switches do not break builds.
        return true;
    }

    if (op != "+=") {
        err << path << ": expected '+=' for " << var << ": " << statement
            << "\n";
        return false;
    }

    for (const std::string& cls : tokens) {
        if (!is_valid_ident(cls)) {
            err << path << ": invalid class name '" << cls << "' in " << var
                << "\n";
            return false;
        }
        if (!seen_classes->insert(cls).second) {
            err << path << ": duplicate class '" << cls << "' in " << var
                << "\n";
            return false;
        }
        lists[list_idx].push_back(cls);
    }
    has_list[list_idx] = true;
    return true;
}

}  // namespace

bool parse_classes_mk(const std::string& path, ClassesMkPlan* plan,
                      std::ostream& err) {
    // Extract `<prefix>` from `<prefix>_classes.mk`.
    const std::string mk_name = base_name(path);
    const size_t suffix_len = std::strlen(kClassesMkSuffix);
    if (mk_name.size() <= suffix_len ||
        mk_name.compare(mk_name.size() - suffix_len, suffix_len,
                        kClassesMkSuffix) != 0) {
        err << path << ": expected filename ending with '" << kClassesMkSuffix
            << "'\n";
        return false;
    }
    *plan = ClassesMkPlan{};
    plan->prefix = mk_name.substr(0, mk_name.size() - suffix_len);

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err << path << ": cannot open file\n";
        return false;
    }

    bool has_parallel_builds = false;
    bool has_list[kNumClassLists] = {};
    std::vector<std::string> lists[kNumClassLists];
    std::set<std::string> seen_classes;

    // Read physical lines, normalize CRLF, strip `#` comments, skip blank
    // lines, and fold trailing `\` continuations into single statements.
    std::string logical;
    bool continuing = false;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        strip_make_comment(&line);
        if (!continuing && line.find_first_not_of(" \t") == std::string::npos) {
            continue;
        }
        if (!line.empty() && line.back() == '\\') {
            line.pop_back();
            logical += line + " ";
            continuing = true;
            continue;
        }
        const std::string stmt = continuing ? (logical + line) : line;
        logical.clear();
        continuing = false;
        if (!parse_statement(path, stmt, plan, &has_parallel_builds, has_list,
                             lists, &seen_classes, err)) {
            return false;
        }
    }
    if (in.bad()) {
        err << path << ": error reading file\n";
        return false;
    }
    if (continuing) {
        err << path << ": ends in an unfinished continuation line\n";
        return false;
    }

    // Verilator always emits `VM_PARALLEL_BUILDS` and all four class/support
    // list sections (even when empty); require all five to catch truncated or
    // incompatible manifests.
    std::string missing;
    if (!has_parallel_builds) {
        missing += std::string(" ") + kParallelBuildsVar;
    }
    for (size_t i = 0; i < kNumClassLists; ++i) {
        if (!has_list[i]) {
            missing += std::string(" ") + kClassListVars[i];
        }
    }
    if (!missing.empty()) {
        err << path << ": missing required declaration(s):" << missing << "\n";
        return false;
    }

    for (size_t i = 0; i < kNumClassLists; ++i) {
        plan->classes.insert(plan->classes.end(), lists[i].begin(),
                             lists[i].end());
    }
    return true;
}

}  // namespace copy_tree
}  // namespace verilator
