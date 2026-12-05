// Configurable N-stage pipeline used to exercise `--output-groups` both with
// parallel builds (`STAGES = 64` + `--output-split`) and with Unity Builds
// (`STAGES = 24` + `--fno-inline`, below Verilator's 128-file parallel
// threshold).
module output_groups #(
    parameter int STAGES = 64
) (
    input  logic        clk,
    input  logic [31:0] a,
    output logic [31:0] y
);
  logic [31:0] t[STAGES + 1];
  assign t[0] = a;
  for (genvar i = 0; i < STAGES; i++) begin : g_stage
    output_groups_stage #(
        .K(i)
    ) u_stage (
        .clk(clk),
        .a  (t[i]),
        .y  (t[i+1])
    );
  end
  assign y = t[STAGES];
endmodule
