/**
 * @file classes_mk.h
 * @brief Parser for Verilator-generated `<prefix>_classes.mk` manifests.
 *
 * Verilator emits `<prefix>_classes.mk` alongside generated C++ sources to
 * tell the build system:
 *   1. Whether the model is large enough to warrant parallel per-file
 *      compilation (`VM_PARALLEL_BUILDS = 1`) or small enough for a single
 *      Unity Build translation unit (`VM_PARALLEL_BUILDS = 0`).
 *   2. Which C++ stems (`<stem>.cpp`) make up the model's fast-path and
 *      slow-path class/support code.
 */

#ifndef VERILATOR_PRIVATE_CLASSES_MK_H_
#define VERILATOR_PRIVATE_CLASSES_MK_H_

#include <iosfwd>
#include <string>
#include <vector>

namespace verilator {
namespace copy_tree {

// Parsed compilation plan extracted from `<prefix>_classes.mk`.
struct ClassesMkPlan {
    // Model prefix derived from `<prefix>_classes.mk` (e.g. `Vtop`).
    std::string prefix;
    // True when `VM_PARALLEL_BUILDS = 1`; false when Verilator recommends a
    // Unity Build (`VM_PARALLEL_BUILDS = 0`).
    bool parallel_builds = false;
    // Deduplicated C++ stems ordered as in Verilator's `verilated.mk`:
    // `VM_CLASSES_FAST`, `VM_SUPPORT_FAST`, `VM_CLASSES_SLOW`,
    // `VM_SUPPORT_SLOW`.
    std::vector<std::string> classes;
};

// Parses `path` into `*plan`. Returns false and writes a diagnostic to `err`
// if the file cannot be read or violates the expected `classes.mk` schema.
bool parse_classes_mk(const std::string& path, ClassesMkPlan* plan,
                      std::ostream& err);

}  // namespace copy_tree
}  // namespace verilator

#endif  // VERILATOR_PRIVATE_CLASSES_MK_H_
