#include <verilated.h>

#include <memory>

#include "Vmain_model.h"
#include "gtest/gtest.h"

// Required by Verilator on macOS.
double sc_time_stamp() { return 0; }

// C ABI lifecycle functions emitted by Verilator's `--lib-create` wrapper
// `.cpp` file, which is not listed in `<prefix>_classes.mk` and must still be
// compiled and linked into the `verilator_cc_library` archive.
extern "C" {
void* custom_lib_wrapper_protectlib_create(const char* scopep__V);
void custom_lib_wrapper_protectlib_final(void* vhandlep__V);
}

namespace {

// Exercises `create` and `final` from the unlisted `--lib-create` wrapper (real
// external calls that cannot be folded away under `-O2`, while avoiding
// `combo_update` which reads uninitialized `m_seqnum` in Verilator 5.046), and
// verifies functional evaluation through the normal `Vmain_model` interface.
TEST(LibCreateTest, ExecutesCompiledUnlistedWrapperLifecycle) {
    void* handle = custom_lib_wrapper_protectlib_create("lib");
    ASSERT_NE(handle, nullptr);
    custom_lib_wrapper_protectlib_final(handle);

    auto dut = std::make_unique<Vmain_model>("dut");
    dut->a = 1000u;
    dut->b = 337u;
    dut->eval();
    EXPECT_EQ(dut->sum, 1337u);

    dut->a = 2000u;
    dut->b = 222u;
    dut->eval();
    EXPECT_EQ(dut->sum, 2222u);
    dut->final();
}

}  // namespace
