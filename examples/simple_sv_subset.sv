module simple_sv_subset;
  logic clk = 1'b0;
  logic d = 1'bx;
  logic q;
  logic q_n;
  logic y;

  assign q_n = ~q;
  assign y = q ^ d;
  always_ff @(posedge clk) q <= d;

  initial begin
    #0 $display("t={time} clk={clk} d={d} q={q} q_n={q_n} y={y}");
    #1 d = 1'b1;
    #1 clk = 1'b1;
    #0 $display("t={time} clk={clk} d={d} q={q} q_n={q_n} y={y}");
    #0 $expect(q, 1'b1);
    #1 d = 1'b0;
    #1 clk = 1'b0;
    #1 clk = 1'b1;
    #0 $display("t={time} clk={clk} d={d} q={q} q_n={q_n} y={y}");
    #0 $expect(q, 1'b0);
    #0 $finish;
  end
endmodule
