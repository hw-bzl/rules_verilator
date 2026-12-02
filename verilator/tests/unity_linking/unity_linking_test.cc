#include <svdpi.h>
#include <verilated.h>

#include <memory>

#include "Vdpi_model_a.h"
#include "Vdpi_model_b.h"
#include "Vimp_header_model.h"
#include "Vmain_model.h"
#include "gtest/gtest.h"

// Required by Verilator on macOS.
double sc_time_stamp() { return 0; }

namespace {

// Verifies that keeping `<prefix>__Dpi.cpp` and `<prefix>__main.cpp` outside
// `<prefix>__ALL.cpp` preserves static-archive on-demand linking:
//   - Two Unity-built models (`dpi_model_a`, `dpi_model_b`) exporting the same
//     DPI function name (`dpi_shared_transform`) link into one binary when
//     called through their class-scoped methods.
//   - A model generated with `--main` (`main_model`) links cleanly alongside
//     our own `int main()` below without duplicate-symbol errors.
TEST(UnityLinkingTest, MultipleModelsWithIdenticalDpiExportsAndCustomMainLink) {
    auto model_a = std::make_unique<Vdpi_model_a>("a");
    auto model_b = std::make_unique<Vdpi_model_b>("b");
    auto model_m = std::make_unique<Vmain_model>("m");

    model_a->x = 32;
    model_a->eval();
    EXPECT_EQ(model_a->y, 42u);

    model_b->x = 0x5a5a5a00u;
    model_b->eval();
    EXPECT_EQ(model_b->y, 0x0000005au);

    model_m->a = 123;
    model_m->b = 456;
    model_m->eval();
    EXPECT_EQ(model_m->sum, 579u);

    svScope scope_a = svGetScopeFromName("a.dpi_model_a");
    ASSERT_NE(scope_a, nullptr);
    svSetScope(scope_a);
    EXPECT_EQ(Vdpi_model_a::dpi_shared_transform(7), 22);

    svScope scope_b = svGetScopeFromName("b.dpi_model_b");
    ASSERT_NE(scope_b, nullptr);
    svSetScope(scope_b);
    EXPECT_EQ(Vdpi_model_b::dpi_shared_transform(7), 37);
}

// Verifies `allow_unity_build = False` compiles each generated `.cpp` file
// separately so per-file `static` helpers injected via `` `systemc_imp_header ``
// do not collide in a single Unity translation unit.
TEST(UnityLinkingTest, UnityBuildOptOutSupportsPerFileSystemcImpHeader) {
    auto dut = std::make_unique<Vimp_header_model>("imp");
    dut->x = 35;
    dut->eval();
    EXPECT_EQ(dut->y, 42u);
}

}  // namespace

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
