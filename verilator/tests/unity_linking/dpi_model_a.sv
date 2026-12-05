module dpi_model_a (
    input  logic [31:0] x,
    output logic [31:0] y
);
  assign y = x + 32'd10;

  export "DPI-C" function dpi_shared_transform;
  function int dpi_shared_transform(input int v);
    return v * 3 + 1;
  endfunction

`systemc_implementation
#if defined(__INCLUDE_LEVEL__) && __INCLUDE_LEVEL__ < 1
#error "Expected unity-included unit to preserve __INCLUDE_LEVEL__ >= 1"
#endif
`verilog
endmodule
