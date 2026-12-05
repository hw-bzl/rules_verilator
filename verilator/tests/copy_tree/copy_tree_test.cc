/**
 * @file copy_tree_test.cc
 * @brief In-process unit tests for `classes_mk` parsing and
 *        `verilator_copy_tree` source/header materialization.
 */

#include "verilator/private/verilator_copy_tree.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "gtest/gtest.h"

namespace {

bool MakeDir(const std::string& path) {
#ifdef _WIN32
    return _mkdir(path.c_str()) == 0 || errno == EEXIST;
#else
    return mkdir(path.c_str(), 0700) == 0 || errno == EEXIST;
#endif
}

std::string ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        ADD_FAILURE() << "Cannot read " << path;
        return "";
    }
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::set<std::string> ListDir(const std::string& path) {
    std::set<std::string> entries;
#ifdef _WIN32
    WIN32_FIND_DATAA find_data = {};
    HANDLE handle = FindFirstFileA((path + "\\*").c_str(), &find_data);
    if (handle == INVALID_HANDLE_VALUE) {
        ADD_FAILURE() << "Cannot list " << path;
        return entries;
    }
    do {
        const std::string name = find_data.cFileName;
        if (name != "." && name != "..") {
            entries.insert(name);
        }
    } while (FindNextFileA(handle, &find_data) != 0);
    FindClose(handle);
#else
    DIR* dir = opendir(path.c_str());
    if (dir == nullptr) {
        ADD_FAILURE() << "Cannot list " << path;
        return entries;
    }
    for (dirent* entry = readdir(dir); entry != nullptr; entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name != "." && name != "..") {
            entries.insert(name);
        }
    }
    closedir(dir);
#endif
    return entries;
}

std::set<std::string> ListExt(const std::string& path, const std::string& ext) {
    std::set<std::string> matched;
    for (const std::string& name : ListDir(path)) {
        if (name.size() > ext.size() &&
            name.compare(name.size() - ext.size(), ext.size(), ext) == 0) {
            matched.insert(name);
        }
    }
    return matched;
}

std::string BuildClassesMk(
    bool parallel_builds,
    const std::map<std::string, std::string>& class_lists,
    const std::set<std::string>& omit = {},
    const std::string& extra_lines = "") {
    static const char* const kLists[] = {
        "VM_CLASSES_FAST",
        "VM_SUPPORT_FAST",
        "VM_CLASSES_SLOW",
        "VM_SUPPORT_SLOW",
    };

    std::string mk = "# Verilated -*- Makefile -*-\nVM_C11 = 1\n";
    if (!extra_lines.empty()) {
        mk += extra_lines + "\n";
    }
    if (omit.count("VM_PARALLEL_BUILDS") == 0) {
        mk += std::string("VM_PARALLEL_BUILDS = ") +
              (parallel_builds ? "1" : "0") + "\n";
    }
    for (const char* list : kLists) {
        if (omit.count(list) != 0) {
            continue;
        }
        mk += std::string(list) + " += \\\n";
        const auto it = class_lists.find(list);
        if (it != class_lists.end() && !it->second.empty()) {
            mk += "  " + it->second + " \\\n";
        }
        mk += "\n";
    }
    mk += "VM_GLOBAL_FAST += \\\n  verilated \\\n\nVM_GLOBAL_SLOW += \\\n\n";
    return mk;
}

class CopyTreeTest : public testing::Test {
  protected:
    void SetUp() override {
        const testing::TestInfo* info =
            testing::UnitTest::GetInstance()->current_test_info();
        std::string name =
            std::string(info->test_suite_name()) + "_" + info->name();
        std::replace(name.begin(), name.end(), '/', '_');

        const char* tmp = std::getenv("TEST_TMPDIR");
        ASSERT_NE(tmp, nullptr);
        base_ = std::string(tmp) + "/" + name;
        ASSERT_TRUE(MakeDir(base_));
        NewCase();
    }

    void NewCase() {
        root_ = base_ + "/case_" + std::to_string(case_id_++);
        files_.clear();
        err_.clear();
        ASSERT_TRUE(MakeDir(root_));
        ASSERT_TRUE(MakeDir(Gen()));
    }

    std::string Gen() const { return root_ + "/gen"; }
    std::string Src() const { return root_ + "/src"; }
    std::string Hdr() const { return root_ + "/hdr"; }
    std::set<std::string> ListCpps(const std::string& p) const {
        return ListExt(p, ".cpp");
    }
    std::set<std::string> ListIncs(const std::string& p) const {
        return ListExt(p, ".inc");
    }
    const std::string& Err() const { return err_; }

    void Write(const std::string& name, const std::string& content) {
        std::ofstream out(Gen() + "/" + name, std::ios::binary);
        out << content;
        ASSERT_TRUE(static_cast<bool>(out));
        files_.push_back(name);
    }

    void WriteStubs(const std::vector<std::string>& names) {
        for (const std::string& name : names) {
            Write(name, "// body of " + name + "\n");
        }
    }

    bool Run(bool allow_unity_build = true) {
        verilator::copy_tree::Options opts;
        opts.src_output = Src();
        opts.hdr_output = Hdr();
        opts.allow_unity_build = allow_unity_build;
        for (const std::string& name : files_) {
            const std::string path = Gen() + "/" + name;
            const size_t dot = name.rfind('.');
            const std::string ext =
                dot == std::string::npos ? "" : name.substr(dot);
            if (ext == ".cpp" || ext == ".h") {
                opts.srcs.push_back(path);
            }
            if (ext == ".h") {
                opts.hdrs.push_back(path);
            }
            if (name.size() >= 11 &&
                name.compare(name.size() - 11, 11, "_classes.mk") == 0) {
                opts.classes_mks.push_back(path);
            }
        }
        std::ostringstream err_stream;
        const bool ok = verilator::copy_tree::execute(opts, err_stream);
        err_ = err_stream.str();
        return ok;
    }

  private:
    std::string base_;
    std::string root_;
    int case_id_ = 0;
    std::vector<std::string> files_;
    std::string err_;
};

TEST_F(CopyTreeTest, WithoutClassesMkCompilesAllSources) {
    WriteStubs({"Vadder.cpp", "Vadder___024root__0.cpp",
                "Vadder__Syms__Slow.cpp", "Vadder.h", "Vadder__pch.h"});

    ASSERT_TRUE(Run()) << Err();
    EXPECT_EQ(ListCpps(Src()),
              (std::set<std::string>{"Vadder.cpp", "Vadder___024root__0.cpp",
                                     "Vadder__Syms__Slow.cpp"}));
    EXPECT_EQ(ListDir(Hdr()),
              (std::set<std::string>{"Vadder.h", "Vadder__pch.h"}));
}

TEST_F(CopyTreeTest, UnityBuildEmitsTextualIncsInOrderAndKeepsHeadersClean) {
    Write("Vadder_classes.mk",
          BuildClassesMk(/*parallel_builds=*/false,
                         {
                             {"VM_CLASSES_FAST", "Vadder Vadder___024root__0"},
                             {"VM_SUPPORT_FAST", "Vadder__Trace__0"},
                             {"VM_CLASSES_SLOW", "Vadder___024root__Slow"},
                             {"VM_SUPPORT_SLOW", "Vadder__Syms__Slow"},
                         }));
    WriteStubs({"Vadder.cpp", "Vadder___024root__0.cpp", "Vadder__Trace__0.cpp",
                "Vadder___024root__Slow.cpp", "Vadder__Syms__Slow.cpp",
                "Vadder.h", "Vadder__pch.h"});

    ASSERT_TRUE(Run()) << Err();
    EXPECT_EQ(ListCpps(Src()), (std::set<std::string>{"Vadder__ALL.cpp"}));
    EXPECT_EQ(ListIncs(Src()),
              (std::set<std::string>{"Vadder.cpp.inc",
                                     "Vadder___024root__0.cpp.inc",
                                     "Vadder__Trace__0.cpp.inc",
                                     "Vadder___024root__Slow.cpp.inc",
                                     "Vadder__Syms__Slow.cpp.inc"}));
    EXPECT_EQ(ReadFile(Src() + "/Vadder__ALL.cpp"),
              "// DESCRIPTION: Generated by verilator_includer via makefile\n"
              "#define VL_INCLUDE_OPT include\n"
              "#include \"Vadder.cpp.inc\"\n"
              "#include \"Vadder___024root__0.cpp.inc\"\n"
              "#include \"Vadder__Trace__0.cpp.inc\"\n"
              "#include \"Vadder___024root__Slow.cpp.inc\"\n"
              "#include \"Vadder__Syms__Slow.cpp.inc\"\n");
    EXPECT_EQ(ReadFile(Src() + "/Vadder.cpp.inc"), "// body of Vadder.cpp\n");
    EXPECT_EQ(ListDir(Hdr()),
              (std::set<std::string>{"Vadder.h", "Vadder__pch.h"}));
}

TEST_F(CopyTreeTest, UnityBuildIsolatesMainDpiAndUnlistedWrappers) {
    Write("Vtop_classes.mk",
          BuildClassesMk(
              /*parallel_builds=*/false,
              {
                  {"VM_CLASSES_FAST", "Vtop Vtop___024root__0 Vtop__main"},
                  {"VM_SUPPORT_FAST", "Vtop__Dpi"},
                  {"VM_CLASSES_SLOW", "Vtop___024root__Slow"},
                  {"VM_SUPPORT_SLOW", "Vtop__Syms__Slow"},
              }));
    WriteStubs({"top_protect.cpp", "Vtop.cpp", "Vtop___024root__0.cpp",
                "Vtop__main.cpp", "Vtop__Dpi.cpp", "Vtop___024root__Slow.cpp",
                "Vtop__Syms__Slow.cpp", "Vtop.h"});

    ASSERT_TRUE(Run()) << Err();
    EXPECT_EQ(ListCpps(Src()),
              (std::set<std::string>{"Vtop__ALL.cpp", "Vtop__main.cpp",
                                     "Vtop__Dpi.cpp", "top_protect.cpp"}));
    EXPECT_EQ(ReadFile(Src() + "/Vtop__ALL.cpp").find("Vtop__main"),
              std::string::npos);
    EXPECT_EQ(ReadFile(Src() + "/Vtop__ALL.cpp").find("Vtop__Dpi"),
              std::string::npos);
}

TEST_F(CopyTreeTest, ParallelAndOptOutModesCompileSourcesSeparately) {
    for (bool parallel_flag : {true, false}) {
        NewCase();
        Write("Vmod_classes.mk",
              BuildClassesMk(parallel_flag,
                             {
                                 {"VM_CLASSES_FAST", "Vmod Vmod___024root__0"},
                                 {"VM_SUPPORT_SLOW", "Vmod__Syms__Slow"},
                             }));
        WriteStubs({"Vmod.cpp", "Vmod___024root__0.cpp", "Vmod__Syms__Slow.cpp",
                    "Vmod.h"});

        ASSERT_TRUE(Run(/*allow_unity_build=*/parallel_flag)) << Err();
        EXPECT_EQ(ListCpps(Src()),
                  (std::set<std::string>{"Vmod.cpp", "Vmod___024root__0.cpp",
                                         "Vmod__Syms__Slow.cpp"}));
        EXPECT_TRUE(ListIncs(Src()).empty());
    }
}

TEST_F(CopyTreeTest, OutputGroupsRewritesIncludesToTextualIncs) {
    Write("Vgrp_classes.mk",
          BuildClassesMk(
              /*parallel_builds=*/true,
              {
                  {"VM_CLASSES_FAST", "Vgrp_vm_classes_0 Vgrp___024root__2"},
                  {"VM_CLASSES_SLOW", "Vgrp_vm_classes_Slow_0"},
                  {"VM_SUPPORT_SLOW", "Vgrp__Syms__Slow"},
              }));
    Write("Vgrp_vm_classes_0.cpp",
          "// Verilated -*- C++ -*-\n"
          "#include \"Vgrp.cpp\"\n"
          "#include \"Vgrp___024root__0.cpp\"\n"
          "#include \"Vgrp___024root__1.cpp\"\n"
          "#include \"Vgrp__main.cpp\"\n");
    Write("Vgrp_vm_classes_Slow_0.cpp",
          "// Verilated -*- C++ -*-\n"
          "#include \"Vgrp___024root__Slow.cpp\"\n"
          "#include \"Vgrp___024root__0__Slow.cpp\"\n");
    WriteStubs({"Vgrp.cpp", "Vgrp___024root__0.cpp", "Vgrp___024root__1.cpp",
                "Vgrp___024root__2.cpp", "Vgrp__main.cpp",
                "Vgrp___024root__Slow.cpp", "Vgrp___024root__0__Slow.cpp",
                "Vgrp__Syms__Slow.cpp", "Vgrp.h"});

    ASSERT_TRUE(Run()) << Err();
    EXPECT_EQ(ListCpps(Src()),
              (std::set<std::string>{"Vgrp_vm_classes_0.cpp",
                                     "Vgrp___024root__2.cpp",
                                     "Vgrp_vm_classes_Slow_0.cpp",
                                     "Vgrp__Syms__Slow.cpp", "Vgrp__main.cpp"}));
    EXPECT_EQ(ListIncs(Src()),
              (std::set<std::string>{"Vgrp.cpp.inc", "Vgrp___024root__0.cpp.inc",
                                     "Vgrp___024root__1.cpp.inc",
                                     "Vgrp___024root__Slow.cpp.inc",
                                     "Vgrp___024root__0__Slow.cpp.inc"}));
    EXPECT_EQ(ReadFile(Src() + "/Vgrp_vm_classes_0.cpp"),
              "// Verilated -*- C++ -*-\n"
              "#include \"Vgrp.cpp.inc\"\n"
              "#include \"Vgrp___024root__0.cpp.inc\"\n"
              "#include \"Vgrp___024root__1.cpp.inc\"\n");
    EXPECT_EQ(ListDir(Hdr()), (std::set<std::string>{"Vgrp.h"}));
}

TEST_F(CopyTreeTest, UnityBuildAndOutputGroupsComposeCleanly) {
    // Verilator emits `--output-groups` wrappers independently of
    // `VM_PARALLEL_BUILDS`. Verify both `allow_unity_build = true` (where
    // `__ALL.cpp` includes rewritten `<group>.cpp.inc` wrappers) and
    // `allow_unity_build = false` (where `<group>.cpp` wrappers compile
    // separately).
    for (bool allow_unity : {true, false}) {
        NewCase();
        Write("Vgrp_classes.mk",
              BuildClassesMk(
                  /*parallel_builds=*/false,
                  {
                      {"VM_CLASSES_FAST",
                       "Vgrp_vm_classes_0 Vgrp___024root__2"},
                      {"VM_SUPPORT_FAST", "Vgrp__Dpi"},
                      {"VM_CLASSES_SLOW", "Vgrp_vm_classes_Slow_0"},
                      {"VM_SUPPORT_SLOW", "Vgrp__Syms__Slow"},
                  }));
        Write("Vgrp_vm_classes_0.cpp",
              "// Verilated -*- C++ -*-\n"
              "#include \"Vgrp.cpp\"\n"
              "#include \"Vgrp___024root__0.cpp\"\n"
              "#include \"Vgrp___024root__1.cpp\"\n"
              "#include \"Vgrp__main.cpp\"\n");
        Write("Vgrp_vm_classes_Slow_0.cpp",
              "// Verilated -*- C++ -*-\n"
              "#include \"Vgrp___024root__Slow.cpp\"\n"
              "#include \"Vgrp___024root__0__Slow.cpp\"\n");
        WriteStubs({"grp_protect.cpp", "Vgrp.cpp", "Vgrp___024root__0.cpp",
                    "Vgrp___024root__1.cpp", "Vgrp___024root__2.cpp",
                    "Vgrp__Dpi.cpp", "Vgrp__main.cpp",
                    "Vgrp___024root__Slow.cpp", "Vgrp___024root__0__Slow.cpp",
                    "Vgrp__Syms__Slow.cpp", "Vgrp.h"});

        ASSERT_TRUE(Run(allow_unity)) << Err();
        if (allow_unity) {
            EXPECT_EQ(ListCpps(Src()),
                      (std::set<std::string>{"Vgrp__ALL.cpp", "Vgrp__Dpi.cpp",
                                             "Vgrp__main.cpp",
                                             "grp_protect.cpp"}));
            EXPECT_EQ(ListIncs(Src()),
                      (std::set<std::string>{
                          "Vgrp_vm_classes_0.cpp.inc",
                          "Vgrp___024root__2.cpp.inc",
                          "Vgrp_vm_classes_Slow_0.cpp.inc",
                          "Vgrp__Syms__Slow.cpp.inc",
                          "Vgrp.cpp.inc",
                          "Vgrp___024root__0.cpp.inc",
                          "Vgrp___024root__1.cpp.inc",
                          "Vgrp___024root__Slow.cpp.inc",
                          "Vgrp___024root__0__Slow.cpp.inc"}));
            EXPECT_EQ(
                ReadFile(Src() + "/Vgrp__ALL.cpp"),
                "// DESCRIPTION: Generated by verilator_includer via makefile\n"
                "#define VL_INCLUDE_OPT include\n"
                "#include \"Vgrp_vm_classes_0.cpp.inc\"\n"
                "#include \"Vgrp___024root__2.cpp.inc\"\n"
                "#include \"Vgrp_vm_classes_Slow_0.cpp.inc\"\n"
                "#include \"Vgrp__Syms__Slow.cpp.inc\"\n");
            EXPECT_EQ(ReadFile(Src() + "/Vgrp_vm_classes_0.cpp.inc"),
                      "// Verilated -*- C++ -*-\n"
                      "#include \"Vgrp.cpp.inc\"\n"
                      "#include \"Vgrp___024root__0.cpp.inc\"\n"
                      "#include \"Vgrp___024root__1.cpp.inc\"\n");
        } else {
            EXPECT_EQ(ListCpps(Src()),
                      (std::set<std::string>{
                          "Vgrp_vm_classes_0.cpp", "Vgrp___024root__2.cpp",
                          "Vgrp_vm_classes_Slow_0.cpp", "Vgrp__Syms__Slow.cpp",
                          "Vgrp__Dpi.cpp", "Vgrp__main.cpp",
                          "grp_protect.cpp"}));
            EXPECT_EQ(ListIncs(Src()),
                      (std::set<std::string>{
                          "Vgrp.cpp.inc", "Vgrp___024root__0.cpp.inc",
                          "Vgrp___024root__1.cpp.inc",
                          "Vgrp___024root__Slow.cpp.inc",
                          "Vgrp___024root__0__Slow.cpp.inc"}));
        }
        EXPECT_EQ(ListDir(Hdr()), (std::set<std::string>{"Vgrp.h"}));
    }
}

TEST_F(CopyTreeTest, ToleratesFutureMetadataVariablesEmptyListsAndCrlf) {
    std::string mk = BuildClassesMk(
        /*parallel_builds=*/false, {{"VM_CLASSES_FAST", "Vt"}}, {},
        "VM_DPI=1\nVM_FUTURE_MODE := fast\nVM_OPT ?= 0 # see $(MAKE)\n"
        "VM_GLOBAL_EXTRA += a b");
    for (size_t pos = mk.find('\n'); pos != std::string::npos;
         pos = mk.find('\n', pos + 2)) {
        mk.insert(pos, "\r");
    }
    Write("Vt_classes.mk", mk);
    WriteStubs({"Vt.cpp", "Vt.h"});

    ASSERT_TRUE(Run()) << Err();
    EXPECT_EQ(ListCpps(Src()), (std::set<std::string>{"Vt__ALL.cpp"}));
}

TEST_F(CopyTreeTest, ValidationErrorsAreReportedLoudly) {
    // Unity output filename collision.
    Write("Vt_classes.mk",
          BuildClassesMk(/*parallel_builds=*/false,
                         {{"VM_CLASSES_FAST", "Vt"}}));
    WriteStubs({"Vt.cpp", "Vt__ALL.cpp"});
    EXPECT_FALSE(Run());
    EXPECT_NE(Err().find("Vt__ALL.cpp collides"), std::string::npos) << Err();

    // Missing required declarations.
    NewCase();
    Write("Vt_classes.mk",
          BuildClassesMk(/*parallel_builds=*/false, {{"VM_CLASSES_FAST", "Vt"}},
                         {"VM_PARALLEL_BUILDS", "VM_SUPPORT_SLOW"}));
    WriteStubs({"Vt.cpp"});
    EXPECT_FALSE(Run());
    EXPECT_NE(Err().find("missing required declaration(s):"
                         " VM_PARALLEL_BUILDS VM_SUPPORT_SLOW"),
              std::string::npos)
        << Err();

    // Unfinished trailing continuation, duplicate class, missing .cpp file.
    NewCase();
    Write("Vt_classes.mk", "VM_CLASSES_FAST += \\\n  Vt \\\n");
    WriteStubs({"Vt.cpp"});
    EXPECT_FALSE(Run());
    EXPECT_NE(Err().find("unfinished continuation"), std::string::npos);

    NewCase();
    Write("Vt_classes.mk",
          BuildClassesMk(/*parallel_builds=*/false,
                         {{"VM_CLASSES_FAST", "Vt"},
                          {"VM_SUPPORT_SLOW", "Vt"}}));
    WriteStubs({"Vt.cpp"});
    EXPECT_FALSE(Run());
    EXPECT_NE(Err().find("duplicate class 'Vt'"), std::string::npos);

    NewCase();
    Write("Vt_classes.mk",
          BuildClassesMk(/*parallel_builds=*/false,
                         {{"VM_CLASSES_FAST", "Vt Vmissing"}}));
    WriteStubs({"Vt.cpp"});
    EXPECT_FALSE(Run());
    EXPECT_NE(Err().find("without matching Vmissing.cpp"), std::string::npos);

    // Unsupported Make constructs or invalid variable forms.
    for (const char* bad_line : {"ifeq (1,1)", "include extra.mk",
                                 "VM_PARALLEL_BUILDS = 2",
                                 "VM_PARALLEL_BUILDS += 1",
                                 "VM_CLASSES_FAST = Vt",
                                 "VM_CLASSES_FAST += $(EXTRA)"}) {
        NewCase();
        Write("Vt_classes.mk",
              BuildClassesMk(/*parallel_builds=*/false,
                             {{"VM_CLASSES_FAST", "Vt"}}, {}, bad_line));
        WriteStubs({"Vt.cpp"});
        EXPECT_FALSE(Run()) << "Expected failure for: " << bad_line;
    }
}

TEST_F(CopyTreeTest, CliArgValidation) {
    {
        const char* argv[] = {"verilator_copy_tree", "--src_output=/tmp/a"};
        std::ostringstream err;
        EXPECT_EQ(verilator::copy_tree::run(2, argv, err), 1);
    }
    {
        const char* argv[] = {"verilator_copy_tree", "--src_output=/tmp/a",
                              "--hdr_output=/tmp/b", "--classes=a_classes.mk",
                              "--classes=b_classes.mk"};
        std::ostringstream err;
        EXPECT_EQ(verilator::copy_tree::run(5, argv, err), 1);
        EXPECT_NE(err.str().find("Expected at most one --classes"),
                  std::string::npos);
    }
    {
        const char* argv[] = {"verilator_copy_tree", "--src_output=/tmp/a",
                              "--hdr_output=/tmp/b",
                              "--allow_unity_build=maybe"};
        std::ostringstream err;
        EXPECT_EQ(verilator::copy_tree::run(4, argv, err), 1);
        EXPECT_NE(err.str().find("Invalid --allow_unity_build value"),
                  std::string::npos);
    }
}

}  // namespace
