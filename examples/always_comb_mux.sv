module always_comb_mux;
  logic sel = 1'b0;
  logic a = 1'b1;
  logic b = 1'b0;
  logic y;
  logic z;

  assign y = sel ? a : b;

  always_comb begin
    if (sel) z = b; else z = a;
  end

  initial begin
    #0 $display("t={time} sel={sel} a={a} b={b} y={y} z={z}");
    #0 $expect(y, 1'b0);
    #0 $expect(z, 1'b1);
    #1 sel = 1'b1;
    #0 $display("t={time} sel={sel} a={a} b={b} y={y} z={z}");
    #0 $expect(y, 1'b1);
    #0 $expect(z, 1'b0);
    #1 sel = 1'bx;
    #0 $display("t={time} sel={sel} a={a} b={b} y={y} z={z}");
    #0 $expect(y, 1'bx);
    #0 $expect(z, 1'bx);
    #0 $finish;
  end
endmodule
