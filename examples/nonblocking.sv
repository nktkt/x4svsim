module nonblocking;
  logic q = 1'b0;
  logic seen;

  assign seen = q;

  initial begin
    #1 q <= 1'b1;
    #0 $expect(q, 1'b1);
    #0 $display("t={time} q={q} seen={seen}");
    #1 q <= 1'b0;
    #0 $expect(seen, 1'b0);
    #0 $finish;
  end
endmodule
