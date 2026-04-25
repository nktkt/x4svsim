module constants;
  logic sel = 1'b0;
  logic y;
  logic z;
  logic inv;

  assign y = sel ? 1'b1 : 1'b0;
  assign inv = ~1'b0;

  always_comb begin
    if (sel) z = 1'b0; else z = 1'b1;
  end

  initial begin
    #0 $display("t={time} sel={sel} y={y} z={z} inv={inv}");
    #0 $expect(y, 1'b0);
    #0 $expect(z, 1'b1);
    #0 $expect(inv, 1'b1);
    #1 sel = 1'b1;
    #0 $display("t={time} sel={sel} y={y} z={z} inv={inv}");
    #0 $expect(y, 1'b1);
    #0 $expect(z, 1'b0);
    #0 $finish;
  end
endmodule
