load("@rules_cc//cc:cc_test.bzl", "cc_test")

package(
    default_applicable_licenses = ["//:package_license"],
    default_visibility = ["//visibility:private"],
)

cc_test(
    name = "copy_tree_test",
    srcs = ["copy_tree_test.cc"],
    deps = [
        "//verilator/private:verilator_copy_tree_lib",
        "@googletest//:gtest_main",
    ],
)
