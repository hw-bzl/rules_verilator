module output_groups_stage #(
    parameter int K = 0
) (
    input  logic        clk,
    input  logic [31:0] a,
    output logic [31:0] y
);
  always_ff @(posedge clk) y <= (a * (K + 3)) ^ ((a >> (K % 7)) + K);
endmodule
