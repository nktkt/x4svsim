module mux2(input logic sel, input logic a, input logic b, output logic y);
  logic nsel;
  assign nsel = ~sel;
  assign y = nsel ? a : b;
endmodule

module instance_top;
  logic sel = 1'b0;
  logic a = 1'b1;
  logic b = 1'b0;
  logic y;

  mux2 u_mux(.sel(sel), .a(a), .b(b), .y(y));

  initial begin
    #0 $display("t={time} sel={sel} a={a} b={b} y={y}");
    #0 $expect(y, 1'b1);
    #1 sel = 1'b1;
    #0 $display("t={time} sel={sel} a={a} b={b} y={y}");
    #0 $expect(y, 1'b0);
    #0 $finish;
  end
endmodule
