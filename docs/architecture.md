# x4svsim Architecture

## Goals

`x4svsim` is designed as a hybrid simulator:

- compiled execution for RTL DUTs
- event-driven execution for SystemVerilog timing and verification code
- selective 4-state semantics
- future UVM, constraint random, and coverage support

## Current MVP

The current MVP contains only the simulation-kernel slice:

```text
Parser/SvSubsetParser -> Program -> Scheduler -> SimContext
                       |
                       +-- RtlNetwork combinational settling
                       +-- 4-state signal store
                       +-- display/expect actions
                       +-- VCD waveform writer
```

The script parser is deliberately temporary. The `SvSubsetParser` adds a small
SystemVerilog-like frontend so real-looking `.sv` examples can lower into the
same product IR before integrating Surelog/UHDM.

## Stable Boundaries

### `LogicVector`

Represents packed 4-state values. This will become the common value type for
debug, tracing, assertions, and fallback interpreted execution.

### `Scheduler`

Orders events by:

1. simulation time
2. SystemVerilog-like region
3. insertion sequence

This gives deterministic behavior and leaves room for adding more LRM regions.

### `RtlNetwork`

Represents the first internal RTL IR. The current subset supports
combinational assignments:

- `buf`
- `not`
- `and`
- `or`
- `xor`
- `mux`

It also supports a minimal clocked register primitive:

- `dff <dst> = <src> on posedge <clock>`

Every external signal update triggers a bounded combinational settle loop.
Clock updates can then trigger DFF assignments, followed by another settle pass.
This is not yet a compiled static schedule, but it creates the boundary that a
CIRCT/MLIR lowering pass can target.

### `Simulator`

Owns runtime execution and diagnostic reporting. Later phases should add:

- net resolution
- force/release overlays
- NBA queues
- process objects
- DPI/VPI calls

### `VcdWriter`

Emits a basic VCD waveform from the runtime signal store. This will later need
selective tracing, but the product now has a debug artifact that can be
inspected outside the CLI.

Runtime names use `$` as a flat instance separator. The VCD writer converts
those names into scopes, so `u_mux$nsel` is declared as signal `nsel` inside
scope `u_mux`.

### `SvSubsetParser`

Recognizes a restricted line-oriented subset:

- `logic`, `wire`, `reg` declarations
- simple one-line module ports, flattened into runtime signals
- named-port module instances of previously parsed modules
- continuous `assign`
- simple literal operands in RTL expressions, such as `1'b1`
- ternary `assign y = sel ? a : b;`
- simple `always_comb begin ... end`
- `always_ff @(posedge clk) q <= d;`
- `initial begin` with delayed blocking assignments
- delayed nonblocking assignments in `initial begin`, scheduled in NBA
- `$display`, `$expect`, and `$finish`

It is not intended to become the final frontend. The production frontend should
replace it with Surelog/UHDM while preserving the current lowering target.

The temporary instance elaborator is deliberately narrow: child modules must be
defined before use, connections must be named, and hierarchy is flattened by
renaming child internals with the instance name.

### Multiple Inputs

The CLI accepts multiple input files. Each file is parsed independently and
merged into one flat `Program`. This is enough for split design/test examples
and keeps the future boundary clear: real hierarchy and instance elaboration
belong in the Surelog/UHDM adapter, not this temporary parser.

The runtime validates the merged flat program before and during simulation.
Duplicate declarations fail before scheduling starts. External updates through
`set` and `tick` must target an existing signal, while combinational outputs may
be created by the RTL settle pass.

## Future Production Architecture

```text
SV source files
  |
  v
Surelog/UHDM
  |
  v
Frontend adapter
  |
  v
CIRCT/MLIR design IR --------+
  |                          |
  v                          v
Compiled RTL engine      Verification/event runtime
  |                          |
  +------------+-------------+
               v
        Unified scheduler
```
