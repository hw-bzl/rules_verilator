/**
 * @file verilator_copy_tree_main.cc
 * @brief Thin CLI entrypoint delegating to `verilator::copy_tree::run` so core
 *        logic can be unit-tested in-process via `verilator_copy_tree_lib`.
 */

#include <iostream>

#include "verilator/private/verilator_copy_tree.h"

int main(int argc, char* argv[]) {
    return verilator::copy_tree::run(argc, argv, std::cerr);
}
