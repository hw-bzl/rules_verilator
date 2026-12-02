#include <verilated.h>

#include <cstdint>
#include <memory>

#include "Voutput_groups.h"
#include "gtest/gtest.h"

// Implementation `.cpp` files must stay internal to the Verilated library and
// must not leak into downstream `public_hdrs`.
#ifdef __has_include
#if __has_include("Voutput_groups___024root__0.cpp") || \
    __has_include("Voutput_groups___024root__0.cpp.inc")
#error "Generated implementation file leaked into public headers"
#endif
#endif

// Required by Verilator on macOS.
double sc_time_stamp() { return 0; }

namespace {

#ifndef K_STAGES
#define K_STAGES 64
#endif

constexpr int kStages = K_STAGES;

uint32_t EvalStage(int k, uint32_t a) {
    return (a * static_cast<uint32_t>(k + 3)) ^
           ((a >> (k % 7)) + static_cast<uint32_t>(k));
}

TEST(OutputGroupsTest, MatchesReferencePipeline) {
    auto dut = std::make_unique<Voutput_groups>();
    uint32_t regs[kStages] = {};
    for (uint32_t cycle = 0; cycle < 3 * kStages; ++cycle) {
        const uint32_t input = cycle * 2654435761u;
        dut->a = input;
        dut->clk = 0;
        dut->eval();
        dut->clk = 1;
        dut->eval();

        for (int k = kStages - 1; k >= 0; --k) {
            regs[k] = EvalStage(k, k == 0 ? input : regs[k - 1]);
        }
        EXPECT_EQ(dut->y, regs[kStages - 1]) << "cycle " << cycle;
    }
}

}  // namespace
