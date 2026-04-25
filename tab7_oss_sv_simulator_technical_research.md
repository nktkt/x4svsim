# Tab 7: OSS SystemVerilog Simulator Technical Research

作成日: 2026-04-25

## 0. Executive Summary

Verilator を超える OSS SystemVerilog シミュレータを作る場合、最も現実的な技術選定は **Surelog/UHDM frontend + CIRCT/MLIR middle-end + hybrid compiled/event/JIT runtime** である。

狙うべき差別化は、単に Verilator より速い 2-state RTL simulator を作ることではない。Verilator はこの領域で非常に強く、成熟度・導入実績・C++ backend・multi-threading・ecosystem の壁が高い。勝ち筋は次の組み合わせにある。

- DUT は Verilator 型の compiled/static scheduled execution で高速化する。
- UVM/testbench は event-driven SV runtime と class/object runtime で実行する。
- 制約ランダム、functional coverage、SVA、VPI/DPI を最初から architecture 上の一級要素として扱う。
- 4-state は全面採用せず、selective 4-state と 2-state lowering を併用する。
- ESSENT/GSIM 系の activity-aware optimization を取り込み、大規模 RISC-V/SoC で Verilator 超えを狙う。

推奨構成:

```text
SystemVerilog sources
  |
  v
Surelog/UHDM frontend
  |
  +--> SV design elaboration / UHDM object model / VPI-compatible DB
  |
  v
MLIR/CIRCT lowering
  |
  +--> design RTL dialects: hw/seq/comb/arc/custom sim dialect
  +--> verification dialects: class/event/constraint/coverage extensions
  |
  v
Hybrid simulator runtime
  |
  +--> AOT compiled RTL engine via LLVM
  +--> event-driven scheduler for SV timing regions
  +--> optional JIT for dynamic/hot testbench code
  +--> selective 4-state value engine
  +--> constraint solver and coverage DB
```

## 1. Comparison Targets

| Target | Position | Strength | Weakness | Design Implication |
|---|---|---|---|---|
| Verilator | C++/SystemC translation, mostly 2-state, compiled-cycle simulator | Very fast RTL, mature, widely used, multi-threaded models | Full commercial-style SV/UVM semantics and 4-state fidelity are not its original center | Use as performance baseline and compiled-DUT reference |
| Icarus Verilog | Event-driven VVP engine | Verilog event semantics, VPI-oriented, simple OSS reference | Slow on large RTL, limited SystemVerilog/UVM | Use as semantic reference for event scheduling, not performance architecture |
| CIRCT Arc / arcilator | MLIR-based cycle simulator research infrastructure | LLVM/MLIR reuse, simulation-specific IR, pass infrastructure | Not a full SV/UVM simulator, Arc is RTL-cycle oriented | Use as middle-end foundation, not as complete product |
| ESSENT / RepCut | FIRRTL-to-C++ simulator research | Activity-aware execution, low-activity optimization, partitioning | FIRRTL/Chisel focus, limited SV feature scope | Borrow optimization strategy |
| GSIM / Khronos / Parendi / GEM | Recent RTL acceleration research | Supernode/activity skipping, memory-access fusion, parallel/GPU/IPU experiments | Usually not full SV/UVM, often research prototype | Borrow acceleration ideas after semantics are stable |
| AMD Vivado Xsim | Proprietary FPGA simulator | Mixed-language/vendor IP integration | Not OSS; ASIC/UVM generality and license constraints differ | Feature reference only, not implementation base |

## 2. Architecture Decision

### 2.1 Recommended Architecture: Hybrid Compiled/Event/JIT

The simulator should have two execution planes.

1. **Design plane**
   - AOT compile RTL into native code through MLIR/LLVM.
   - Use static scheduling when legal.
   - Use activity-aware skipping for low-toggle regions.
   - Use optional multi-thread partitioning for large designs.

2. **Verification plane**
   - Execute SV testbench/UVM with event-driven scheduler.
   - Maintain SV class/object heap, processes, mailboxes, semaphores, events, dynamic data structures.
   - Use JIT only where it pays off: hot sequences, generated constraints, DPI stubs, assertion monitors.

This avoids the two bad extremes:

- A pure event-driven simulator will be too slow for OpenTitan/XiangShan-scale RTL.
- A pure compiled-cycle simulator will keep fighting UVM, constraints, 4-state semantics, and SV timing regions.

### 2.2 Scheduler Model

Implement an IEEE SystemVerilog stratified scheduler as the outer kernel.

Minimum regions for a practical MVP:

- preponed
- active
- inactive
- NBA
- observed
- reactive
- postponed

The compiled RTL engine participates as a scheduled activity inside the kernel. In simple cycle-only designs, this collapses to a fast static loop. In UVM/testbench designs, testbench processes and DUT evaluation interact through the event kernel.

### 2.3 IR Strategy

Use CIRCT/MLIR, but do not rely only on the current Arc dialect.

Recommended IR layers:

| Layer | Purpose |
|---|---|
| UHDM | Frontend interchange and source-level object model |
| CIRCT hw/seq/comb | Structural and RTL operations |
| Arc-like simulation IR | Flattened state transfer, clock domains, memory/state layout |
| Custom sim dialect | Event operations, 4-state values, force/release, net resolution, scheduler boundaries |
| Custom verif dialect | Classes, covergroups, assertions, constraints before runtime lowering |
| LLVM dialect | AOT/JIT native code generation |

Arc is valuable because it already models state transfer functions and simulation state layout. It is insufficient alone because UVM and SV verification require class runtime, scheduler semantics, dynamic processes, coverage, and constraints.

## 3. Translation vs Event-Driven vs JIT

| Approach | Runtime Speed | Compile Time | SV Semantics | Debuggability | Recommendation |
|---|---:|---:|---:|---:|---|
| C++ translation / AOT | Very high | High | Medium | Medium | Use for DUT and stable monitors |
| Event-driven interpreter | Low-Medium | Low | High | High | Use for semantic kernel and dynamic TB |
| LLVM JIT | High after warmup | Medium | High if integrated | Medium-Low | Use selectively |
| Bytecode VM | Medium | Low | High | High | Good fallback for TB, but not DUT |

Decision:

- **AOT first for RTL**.
- **Event-driven VM/runtime for SV dynamic semantics**.
- **JIT as an optimization layer, not the core semantic model**.

## 4. 4-State Support Cost

### 4.1 Why Full 4-State Is Expensive

SystemVerilog has `0`, `1`, `X`, and `Z`, plus net resolution and sometimes strength-like behavior. A naive implementation stores each bit as two bits or more:

- value bit
- known/valid bit
- optional high-impedance/strength metadata

This causes:

- 2x or more value storage.
- More memory bandwidth pressure.
- More complex operator implementations.
- Reduced compiler optimization opportunity.
- Harder vectorization.
- More event activity due to X/Z transitions.

For arithmetic and bitwise logic, common slowdown ranges are:

| Feature | Expected Cost |
|---|---:|
| Simple bitwise 4-state ops | 1.5-3x |
| Wide arithmetic with X propagation | 2-6x |
| Net resolution / tri-state | workload-dependent, often high |
| Full signal tracing with 4-state | memory and I/O dominated |

### 4.2 Recommended 4-State Strategy

Use **selective 4-state**.

| Signal Category | Representation |
|---|---|
| `bit`, proven 2-state temporaries | 1-bit / native integer |
| `logic` requiring X/Z fidelity | 2-bitplane packed vector |
| nets with multiple drivers | resolved net object |
| forced/released objects | runtime override cell |
| assertion/coverage observed signals | preserve 4-state if referenced |
| optimized internal combinational temps | lower to 2-state if safe |

Provide modes:

- `--x-fast`: Verilator-like performance mode.
- `--x-random`: randomized initialization for reset-bug discovery.
- `--x-accurate`: stronger 4-state propagation.
- `--x-debug`: preserve more values for waveform/debug.

The default should be **selective accurate enough for UVM/IP DV**, not maximal gate-level fidelity.

## 5. UVM / Constraint / Coverage Requirements

### 5.1 UVM Support

UVM requires far more than parsing classes. Required runtime features:

- class allocation, inheritance, virtual methods
- parameterized classes
- factory registration and override
- packages and scope resolution
- dynamic arrays, queues, associative arrays
- strings and enums
- mailbox, semaphore, event, process
- fork/join, disable fork, process control
- virtual interfaces
- DPI-C
- VPI object access
- plusargs
- report server and phase scheduler behavior

Priority subset:

1. UVM package elaboration.
2. Basic component hierarchy and factory.
3. Config DB enough for common benches.
4. Sequences/items/drivers/monitors.
5. Objections and phases.
6. Virtual interface binding.
7. RAL subset.

### 5.2 Constraint Random

Implement a dedicated constraint subsystem.

Recommended backend:

- internal normalized constraint IR
- bit-vector solver interface
- SMT backend initially using Boolector/Z3-compatible abstraction
- later custom fast path for common integer/range/dist constraints

Minimum features:

- `rand`, `randc`
- `constraint`
- inline `with`
- `soft`
- implication and if/else constraints
- `solve before`
- `inside`
- `dist`
- `constraint_mode`
- `rand_mode`
- `pre_randomize` and `post_randomize`

Do not embed solver logic directly into the SV AST. Use a separable constraint IR so different solvers can be swapped.

### 5.3 Coverage

Coverage should be native first, UCIS-compatible later.

Minimum features:

- line coverage
- branch coverage
- toggle coverage
- assertion coverage
- covergroup / coverpoint
- bins, ignore_bins, illegal_bins
- cross coverage
- transition bins

Recommended storage:

- native SQLite or compact binary coverage DB
- JSON export for OSS tooling
- UCIS export bridge for industry compatibility

### 5.4 Assertions

Initial SVA scope:

- immediate assertions
- simple concurrent assertions
- `cover property`
- sampled value functions subset
- clocked properties
- basic sequence operators

Full SERE-like semantics can be delayed. The architecture must still reserve a proper assertion monitor layer.

## 6. Benchmark Strategy

### 6.1 Primary Benchmarks

| Benchmark | What It Tests | Success Metric |
|---|---|---|
| OpenTitan Earlgrey Verilator software tests | Real SoC, DPI, software-on-RTL | Build and run compatibility, wall time, simulated cycles/s |
| OpenTitan IP DV | UVM, constrained random, coverage | Replace commercial simulator for selected IP benches |
| Ibex | Small CPU, open DV ecosystem | Fast compile and correctness |
| Rocket Chip | Chisel/FIRRTL CPU | CoreMark/Linux speed vs Verilator |
| BOOM | Medium-large OoO CPU | code size, scheduler scaling |
| XiangShan | Very large CPU | memory use, compile time, large-scale speed |
| Micro SV conformance suite | Language semantics | pass/fail by feature |

### 6.2 Performance Targets

Phase targets:

| Phase | Target |
|---|---|
| MVP RTL | 0.5-1.0x Verilator on small designs; correctness first |
| Optimized RTL | 1.0-2.0x Verilator on Rocket/BOOM without waves |
| Activity-aware RTL | 2.0-5.0x Verilator on low-activity workloads |
| Large CPU research target | approach GSIM-like gains where applicable |
| UVM mode | faster than commercial-style event-only OSS baseline; initially not faster than Verilator RTL-only |

### 6.3 Benchmark Metrics

Record:

- frontend parse/elaboration time
- IR lowering time
- codegen/JIT time
- native compile time if AOT
- simulator binary size
- memory footprint
- simulated cycles/s
- wall time
- CPU time and thread count
- waveform overhead
- coverage overhead
- 2-state vs 4-state slowdown
- event count and active-node ratio

### 6.4 Public Data Points To Use Carefully

Published research reports show strong opportunities, but the numbers are not apples-to-apples with a full SV/UVM simulator.

- ESSENT shows high-performance FIRRTL-to-C++ simulation using essential signal / low-activity ideas.
- GSIM reports large speedups over single-thread Verilator on RISC-V workloads, including Rocket CoreMark and XiangShan Linux boot.
- Arcilator/CIRCT reports Verilator-comparable performance directionally, but full SV/UVM is outside its present core scope.

Use these as architectural evidence, not as direct product performance promises.

## 7. Development Effort Estimate

Assumption: experienced compiler/simulator team, existing frontend and LLVM/CIRCT reuse, no full commercial signoff scope in the first releases.

| Milestone | CIRCT/UHDM Based | From Scratch |
|---|---:|---:|
| SV parser/elaboration usable for RTL | 3-6 months integration | 18-30 months |
| 2-state compiled RTL MVP | 12-18 months / 4-6 engineers | 24-36 months / 5-8 engineers |
| selective 4-state + event scheduler | 18-30 months / 6-8 engineers | 36-48 months / 8-10 engineers |
| practical UVM subset | 30-42 months / 8-12 engineers | 48-72 months / 12+ engineers |
| constraints + functional coverage usable | 36-54 months | 60+ months |
| OpenTitan selected IP DV replacement | 36-48 months | 60+ months |
| broad commercial-style compatibility | 5+ years | 7+ years |

Recommendation: **do not build frontend from scratch**. The cost and compatibility risk are too high.

## 8. License Strategy

### 8.1 Recommended License

Use:

- **Apache-2.0 WITH LLVM-exception** for compiler/runtime core, or
- **Apache-2.0** if LLVM exception is not needed for standalone components.

Reason:

- compatible with LLVM/CIRCT ecosystem
- enterprise adoption friendly
- patent grant included
- no copyleft friction for simulator embedding or commercial flows

### 8.2 Avoid GPL in Core

Avoid linking GPL code into the core simulator. GPL tools can be used in tests or optional adapters, but not in the shipped core runtime.

| Component | License Implication |
|---|---|
| CIRCT/LLVM | Apache-2.0 WITH LLVM-exception |
| Surelog/UHDM | Apache-2.0 ecosystem |
| Verilator code reuse | LGPL-3/Artistic-2.0; avoid copying core implementation unless license plan is explicit |
| Icarus code reuse | GPL; avoid core dependency |
| Solver backend | prefer permissive or optional plugin boundary |

### 8.3 Plugin Boundary

For optional components:

- waveform viewers
- external solvers
- commercial UCIS exporters
- proprietary debug integrations

Use dynamic/plugin boundaries so the open core remains permissive and clean.

## 9. Recommended Implementation Roadmap

### Phase 0: Conformance and Benchmark Harness

Duration: 1-2 months

Deliverables:

- SV micro-test suite
- OpenTitan/Ibex/Rocket benchmark harness
- Verilator baseline scripts
- coverage of NBA, delay, fork/join, class, arrays, X/Z, assertions

### Phase 1: RTL Compiled MVP

Duration: 6-12 months

Deliverables:

- UHDM ingestion
- MLIR lowering for synthesizable RTL
- 2-state native execution
- basic waveform
- DPI subset
- Ibex and small OpenTitan tests

Goal:

- correctness and workflow validation, not speed leadership.

### Phase 2: Simulation IR and Activity Optimization

Duration: 6-12 months

Deliverables:

- explicit state layout
- static scheduling
- activity bits / supernodes
- memory optimization
- basic multi-thread partitioning
- Rocket/BOOM benchmarks

Goal:

- match or exceed Verilator on selected RTL-only workloads.

### Phase 3: Event Kernel and Selective 4-State

Duration: 9-15 months

Deliverables:

- stratified scheduler
- NBA and timing controls
- selective 4-state engine
- net resolution subset
- force/release subset
- assertions subset

Goal:

- pass meaningful SV semantic tests while keeping fast 2-state path.

### Phase 4: UVM Runtime Subset

Duration: 12-18 months

Deliverables:

- class runtime
- UVM package elaboration and execution subset
- factory/config DB/phasing subset
- virtual interfaces
- mailbox/semaphore/process

Goal:

- run small but real UVM benches.

### Phase 5: Constraints and Coverage

Duration: 12-18 months

Deliverables:

- constraint solver IR and backend
- functional coverage DB
- cross coverage subset
- UCIS export prototype
- OpenTitan selected IP DV target

Goal:

- credible OSS replacement path for selected commercial-simulator DV workloads.

## 10. Key Risks

| Risk | Severity | Mitigation |
|---|---:|---|
| Full SV/UVM compatibility scope explodes | High | Define UVM subset and public conformance matrix |
| 4-state slows everything down | High | selective 4-state and mode flags |
| Frontend semantic gaps | High | upstream Surelog/UHDM fixes; add differential tests |
| Constraint solver performance | Medium-High | fast paths for common constraints; SMT fallback |
| Coverage semantics complexity | Medium | native DB first, UCIS exporter later |
| Verilator remains faster on pure RTL | Medium | target mixed RTL+UVM and low-activity workloads |
| Debug/waveform overhead | Medium | lazy tracing and selective probes |
| Multi-thread scaling limited | Medium | activity-aware partitioning before aggressive threads |

## 11. Final Recommendation

Build the simulator as a **permissively licensed MLIR-based hybrid SV simulator**.

Do:

- Use Surelog/UHDM for frontend.
- Use CIRCT/MLIR/LLVM for IR and native codegen.
- Build a custom event scheduler and SV verification runtime.
- Implement selective 4-state, not unconditional full 4-state.
- Borrow ESSENT/GSIM activity-aware ideas.
- Benchmark against Verilator from day one.
- Use Apache-2.0 or Apache-2.0 WITH LLVM-exception.

Do not:

- Write a new SystemVerilog parser from scratch.
- Fork Icarus as the core.
- Copy Verilator internals unless the license strategy is explicit.
- Treat CIRCT Arc as a complete UVM simulator.
- Promise commercial simulator replacement before UVM, constraints, coverage, and VPI are proven.

The first serious product milestone should be:

> Run selected OpenTitan/Ibex/Rocket tests with Verilator-comparable RTL speed, then run a small real UVM environment with native constraints and coverage under the same simulator.

This milestone proves the central thesis: **compiled RTL speed and verification-grade SystemVerilog semantics can coexist in an OSS simulator**.

## 12. Sources

- Verilator overview: https://verilator.org/guide/latest/overview.html
- Verilator language limitations and 2-state/X/Z behavior: https://verilator.org/guide/latest/languages.html
- Verilator copyright/license: https://verilator.org/guide/latest/copyright.html
- Verilator coverage/runtime docs: https://verilator.org/guide/latest/simulating.html
- Verilator repository README: https://github.com/verilator/verilator
- Icarus VVP simulation engine: https://steveicarus.github.io/iverilog/developer/guide/vvp/vvp.html
- Icarus repository/license: https://github.com/steveicarus/iverilog
- CIRCT Arc dialect: https://circt.llvm.org/docs/Dialects/Arc/
- CIRCT getting started / project positioning: https://circt.llvm.org/docs/GettingStarted/
- LLVM license policy: https://llvm.org/docs/DeveloperPolicy.html
- Surelog repository: https://github.com/chipsalliance/Surelog
- UHDM repository: https://github.com/chipsalliance/UHDM
- ESSENT repository: https://github.com/ucsc-vama/essent
- ESSENT WOSET 2021 paper: https://woset-workshop.github.io/PDFs/2021/a23.pdf
- GSIM arXiv summary: https://papers.cool/arxiv/2508.02236
- Parendi arXiv summary: https://papers.cool/arxiv/2403.04714
- OpenTitan Verilator setup: https://opentitan.org/book/doc/getting_started/setup_verilator.html
- OpenTitan DV methodology: https://opentitan.org/book/doc/contributing/dv/methodology/index.html
- OpenTitan DV setup: https://opentitan.org/book/doc/getting_started/setup_dv.html
- CHIPS Alliance UVM support in Verilator: https://www.chipsalliance.org/news/uvm-verilator/
