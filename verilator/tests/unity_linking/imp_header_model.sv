module imp_header_model (
    input  logic [31:0] x,
    output logic [31:0] y
);
  assign y = x + 32'd7;

`systemc_imp_header
// Verilator emits `systemc_imp_header` into every generated implementation `.cpp`
// file of this module, so a non-inline `static` helper requires separate
// per-file translation units (`allow_unity_build = False`).
VL_ATTR_UNUSED static int imp_header_per_tu_helper() { return 7; }
`verilog
endmodule
