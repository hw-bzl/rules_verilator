module dpi_model_b (
    input  logic [31:0] x,
    output logic [31:0] y
);
  assign y = x ^ 32'h5a5a5a5a;

  export "DPI-C" function dpi_shared_transform;
  function int dpi_shared_transform(input int v);
    return v * 5 + 2;
  endfunction
endmodule
