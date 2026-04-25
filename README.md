# x4svsim

`x4svsim` is an early product scaffold for an open source SystemVerilog
simulator that follows the architecture proposed in
`tab7_oss_sv_simulator_technical_research.md`.

This is not a complete SystemVerilog simulator yet. The current deliverable is
a buildable MVP kernel with:

- a stratified event scheduler inspired by SystemVerilog simulation regions
- packed 4-state values: `0`, `1`, `x`, `z`
- a minimal combinational RTL network with 4-state `buf`, `not`, `and`, `or`,
  `xor`, and `mux`
- VCD waveform output
- a small script frontend for exercising scheduler behavior
- a C++ library boundary intended for later Surelog/UHDM and CIRCT integration
- CLI, example, and tests

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

## Run

```bash
./build/x4svsim run examples/basic.x4sv --trace
./build/x4svsim run examples/rtl_comb.x4sv --vcd /tmp/x4svsim.vcd
./build/x4svsim run examples/rtl_seq.x4sv --trace
./build/x4svsim run examples/simple_sv_subset.sv --trace --vcd /tmp/simple.vcd
./build/x4svsim run examples/always_comb_mux.sv --trace
./build/x4svsim run examples/split_design.sv examples/split_tb.x4sv --trace
./build/x4svsim run examples/instance_top.sv --trace
./build/x4svsim run examples/constants.sv --trace
./build/x4svsim run examples/nonblocking.sv --trace
```

## MVP Script Format

```text
signal <name> <value>
comb <dst> = <src>
comb <dst> = not <src>
comb <dst> = and <lhs> <rhs>
comb <dst> = or <lhs> <rhs>
comb <dst> = xor <lhs> <rhs>
comb <dst> = mux <sel> <true> <false>
dff <dst> = <src> on posedge <clock>
at <time> <region> set <name> <value>
at <time> <region> display "message {signal} {time} {region}"
expect <time> <region> <name> <value>
tick <signal> <start> <period> <count>
run <time>
```

Supported regions:

- `preponed`
- `active`
- `inactive`
- `nba`
- `observed`
- `reactive`
- `postponed`

Supported values:

- scalar: `0`, `1`, `x`, `z`
- binary vector: `4'b10xz`
- plain vector: `10xz`

`dff` currently models a minimal 0-to-1 posedge register primitive. It is a
product scaffold for sequential RTL execution, not a complete SystemVerilog
`always_ff` implementation.

## SystemVerilog Subset

Files ending in `.sv` or `.svh` are parsed by a small SystemVerilog-like
frontend. It lowers directly into the same `Program` and `RtlNetwork` runtime
used by `.x4sv` scripts.

Supported subset:

```systemverilog
module top;
  // Simple one-line ports are also supported:
  // module mux2(input logic sel, input logic a, output logic y);

  logic clk = 1'b0;
  logic [3:0] data = 4'b10xz;
  assign y = a & b;
  assign c = sel ? 1'b1 : 1'b0;
  assign m = sel ? a : b;
  assign n = ~y;
  always_ff @(posedge clk) q <= d;
  always_comb begin
    if (sel) out = a; else out = b;
  end
  mux2 u_mux(.sel(sel), .a(a), .b(b), .y(y));

  initial begin
    #1 d = 1'b1;
    #1 q <= d;
    #1 clk = 1'b1;
    #0 $display("t={time} q={q}");
    #0 $expect(q, 1'b1);
    #0 $finish;
  end
endmodule
```

The subset intentionally excludes full expression parsing, multi-line if/else
forms, procedural blocks other than `initial begin` and simple `always_comb`,
deep hierarchy, and real SystemVerilog scheduling edge cases. Module ports are
flattened into runtime signals. Named-port instances of previously declared
modules are lowered by renaming child RTL into the parent module.
Simple 4-state constants in RTL expressions are materialized as internal
signals before lowering. Those internal constant signals are hidden from trace
and VCD output.

## Product Direction

The intended product architecture is:

```text
Surelog/UHDM frontend
  -> CIRCT/MLIR lowering
  -> custom simulation IR
  -> hybrid runtime:
       AOT compiled RTL
       event-driven SV scheduler
       selective 4-state engine
       optional JIT
       constraint solver
       coverage database
```

The current code intentionally keeps the runtime kernel separate from parsing
and CLI concerns so the next step can replace the MVP script parser with a real
UHDM ingestion layer.

## CLI Options

```bash
./build/x4svsim run <file>... [--trace] [--vcd <file>]
```

`--trace` prints scheduled signal changes. `--vcd` writes a basic waveform file
that can be opened by common VCD viewers. Runtime names using `$` as an
instance separator, such as `u_mux$nsel`, are emitted as VCD scopes.

## Diagnostics

The simulator fails fast on structural mistakes that would otherwise hide bugs:

- duplicate signal declarations across merged inputs
- `set` or `tick` targeting a signal that does not exist after design
  elaboration and combinational settling
- unknown RTL sources
- combinational width mismatches

Combinational destinations may be introduced by `comb`/`assign` lowering; they
are materialized during the initial settle pass.

## Roadmap

1. Add a UHDM adapter interface and mock tests.
2. Add a minimal RTL IR with combinational assignments and registers.
3. Lower the RTL IR into scheduled events.
4. Add VCD/FST waveform output.
5. Add selective 2-state lowering for proven-safe signals.
6. Integrate CIRCT/LLVM for compiled design execution.
7. Add SystemVerilog class/runtime support for UVM subsets.
