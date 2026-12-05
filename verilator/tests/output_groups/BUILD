load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@rules_verilog//verilog:defs.bzl", "verilog_library")
load("//verilator:defs.bzl", "verilator_cc_library")

package(
    default_applicable_licenses = ["//:package_license"],
    default_visibility = ["//visibility:private"],
)

verilog_library(
    name = "output_groups",
    srcs = [
        "output_groups.sv",
        "output_groups_stage.sv",
    ],
    top_module = "output_groups",
)

verilator_cc_library(
    name = "output_groups_verilator",
    module = ":output_groups",
    vopts = [
        "-Wall",
        "--output-split",
        "20",
        "--output-groups",
        "2",
    ],
)

# 24 non-inlined stage modules produce ~52 C++ files: enough (>= 16) for
# `--output-groups 2` to emit group wrappers, while staying below Verilator's
# 128-file threshold so `VM_PARALLEL_BUILDS = 0` (Unity Build) is also active.
verilator_cc_library(
    name = "unity_output_groups_verilator",
    module = ":output_groups",
    vopts = [
        "-Wall",
        "-GSTAGES=24",
        "--fno-inline",
        "--output-groups",
        "2",
    ],
)

cc_test(
    name = "output_groups_test",
    srcs = ["output_groups_test.cc"],
    deps = [
        ":output_groups_verilator",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "unity_output_groups_test",
    srcs = ["output_groups_test.cc"],
    copts = ["-DK_STAGES=24"],
    deps = [
        ":unity_output_groups_verilator",
        "@googletest//:gtest_main",
    ],
)
