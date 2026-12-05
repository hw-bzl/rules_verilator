/**
 * @file verilator_copy_tree.h
 * @brief Materializes Verilator-generated C++ compilation units and headers
 *        into Bazel `srcs` and `public_hdrs` TreeArtifact directories.
 */

#ifndef VERILATOR_PRIVATE_VERILATOR_COPY_TREE_H_
#define VERILATOR_PRIVATE_VERILATOR_COPY_TREE_H_

#include <iosfwd>
#include <string>
#include <vector>

namespace verilator {
namespace copy_tree {

struct Options {
    // Output TreeArtifact directory passed to `cc_library.srcs`.
    std::string src_output;
    // Output TreeArtifact directory passed to `cc_library.hdrs` (public_hdrs).
    std::string hdr_output;
    // Candidate files from Verilator's output directory for `src_output`
    // (generated `.cpp` files plus headers needed for local `#include`s).
    std::vector<std::string> srcs;
    // Generated header files to expose in `hdr_output`.
    std::vector<std::string> hdrs;
    // Optional `<prefix>_classes.mk` manifest (at most one per Verilator run).
    std::vector<std::string> classes_mks;
    // When false, overrides `VM_PARALLEL_BUILDS = 0` so each `.cpp` unit
    // compiles as its own translation unit instead of merging into `__ALL.cpp`.
    bool allow_unity_build = true;
};

// Materializes `options.src_output` and `options.hdr_output`. Returns false
// and writes a diagnostic message to `err` on failure.
bool execute(const Options& options, std::ostream& err);

// Parses CLI flags and runs `execute`. Returns process exit status (0 or 1).
int run(int argc, const char* const* argv, std::ostream& err);

}  // namespace copy_tree
}  // namespace verilator

#endif  // VERILATOR_PRIVATE_VERILATOR_COPY_TREE_H_
