load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@rules_verilog//verilog:defs.bzl", "verilog_library")
load("//verilator:defs.bzl", "verilator_cc_library")

package(
    default_applicable_licenses = ["//:package_license"],
    default_visibility = ["//visibility:private"],
)

verilog_library(
    name = "dpi_model_a",
    srcs = ["dpi_model_a.sv"],
    top_module = "dpi_model_a",
)

verilog_library(
    name = "dpi_model_b",
    srcs = ["dpi_model_b.sv"],
    top_module = "dpi_model_b",
)

verilog_library(
    name = "main_model",
    srcs = ["main_model.sv"],
    top_module = "main_model",
)

verilog_library(
    name = "imp_header_model",
    srcs = ["imp_header_model.sv"],
    top_module = "imp_header_model",
)

verilator_cc_library(
    name = "dpi_model_a_verilator",
    module = ":dpi_model_a",
)

verilator_cc_library(
    name = "dpi_model_b_verilator",
    module = ":dpi_model_b",
)

verilator_cc_library(
    name = "main_model_verilator",
    module = ":main_model",
    vopts = [
        "-Wall",
        "--main",
    ],
)

verilator_cc_library(
    name = "imp_header_model_verilator",
    allow_unity_build = False,
    module = ":imp_header_model",
)

verilator_cc_library(
    name = "lib_create_model_verilator",
    module = ":main_model",
    vopts = [
        "-Wall",
        "--lib-create",
        "custom_lib_wrapper",
    ],
)

cc_test(
    name = "unity_linking_test",
    srcs = ["unity_linking_test.cc"],
    deps = [
        ":dpi_model_a_verilator",
        ":dpi_model_b_verilator",
        ":imp_header_model_verilator",
        ":main_model_verilator",
        "@googletest//:gtest",
    ],
)

cc_test(
    name = "lib_create_test",
    srcs = ["lib_create_test.cc"],
    deps = [
        ":lib_create_model_verilator",
        "@googletest//:gtest_main",
    ],
)
