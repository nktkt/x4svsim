#include "x4sv/Parser.hpp"
#include "x4sv/Rtl.hpp"
#include "x4sv/Simulator.hpp"
#include "x4sv/SvSubsetParser.hpp"
#include "x4sv/Value.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <sstream>

int main() {
  {
    auto value = x4sv::LogicVector::parse("4'b10xz");
    assert(value);
    assert(value->width() == 4);
    assert(value->toString() == "10xz");
  }

  {
    auto one = x4sv::LogicVector::parse("1");
    auto zero = x4sv::LogicVector::parse("0");
    auto unknown = x4sv::LogicVector::parse("x");
    auto a = x4sv::LogicVector::parse("4'b1010");
    auto b = x4sv::LogicVector::parse("4'b0011");
    assert(one);
    assert(zero);
    assert(unknown);
    assert(a);
    assert(b);
    auto result = x4sv::logicAnd(*one, *unknown);
    assert(result);
    assert(result->toString() == "x");
    assert(x4sv::logicNot(*unknown).toString() == "x");
    auto selected = x4sv::logicMux(*one, *a, *b);
    assert(selected);
    assert(selected->toString() == "1010");
    auto merged = x4sv::logicMux(*unknown, *a, *b);
    assert(merged);
    assert(merged->toString() == "x01x");
  }

  {
    const char *script = R"(
signal clk 0
signal rst x
at 0 active display "boot rst={rst}"
at 5 nba set rst 0
tick clk 10 10 2
expect 5 observed rst 0
expect 20 observed clk 1
run 25
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
    assert(out.str().find("boot rst=x") != std::string::npos);
  }

  {
    const char *script = R"(
signal a 0
expect 0 observed a 1
run 0
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<failure-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(!result.ok());
    assert(result.failures == 1);
  }

  {
    const char *script = R"(
signal a 0
signal a 1
run 0
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<duplicate-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(!result.ok());
    assert(result.diagnostics.front().find("duplicate signal") !=
           std::string::npos);
  }

  {
    const char *script = R"(
at 0 active set missing 1
run 0
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<unknown-set-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(!result.ok());
    assert(result.diagnostics.front().find("unknown target signal") !=
           std::string::npos);
  }

  {
    const char *script = R"(
signal a 1
signal b x
comb y = and a b
comb n = not y
expect 0 observed y x
expect 0 observed n x
at 5 active set b 1
expect 5 observed y 1
expect 5 observed n 0
run 5
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<rtl-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    const auto path =
        std::filesystem::temp_directory_path() / "x4svsim_const_test.vcd";
    x4sv::RunOptions options;
    options.trace = true;
    options.vcdPath = path;
    auto result = simulator.run(parsed.program, out, err, options);
    assert(result.ok());
    assert(out.str().find("__x4_const_") == std::string::npos);

    std::ifstream vcd(path);
    std::stringstream contents;
    contents << vcd.rdbuf();
    assert(contents.str().find("__x4_const_") == std::string::npos);
    std::filesystem::remove(path);
  }

  {
    const char *script = R"(
signal clk 0
signal d x
signal q x
dff q = d on posedge clk
at 1 active set d 1
at 2 active set clk 1
expect 2 observed q 1
at 3 active set d 0
at 4 active set clk 0
at 5 active set clk 1
expect 5 observed q 0
run 5
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<dff-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
  }

  {
    const char *script = R"(
signal a 0
comb y = not a
at 1 active set a 1
run 1
)";
    std::istringstream input(script);
    x4sv::Parser parser;
    auto parsed = parser.parse(input, "<vcd-test>");
    assert(parsed.ok());

    const auto path =
        std::filesystem::temp_directory_path() / "x4svsim_test.vcd";
    x4sv::RunOptions options;
    options.vcdPath = path;

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err, options);
    assert(result.ok());

    std::ifstream vcd(path);
    std::stringstream contents;
    contents << vcd.rdbuf();
    assert(contents.str().find("$enddefinitions") != std::string::npos);
    assert(contents.str().find(" y ") != std::string::npos);
    std::filesystem::remove(path);
  }

  {
    const char *source = R"(
module top;
  logic clk = 0;
  logic d = 1'bx;
  logic q;
  logic q_n;

  assign q_n = ~q;
  always_ff @(posedge clk) q <= d;

  initial begin
    #0 $display("t={time} clk={clk} d={d} q={q} q_n={q_n}");
    #1 d = 1'b1;
    #1 clk = 1'b1;
    #0 $expect(q, 1'b1);
    #1 d = 1'b0;
    #1 clk = 1'b0;
    #1 clk = 1'b1;
    #0 $expect(q, 1'b0);
    #0 $finish;
  end
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<sv-subset-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
    assert(out.str().find("clk=0") != std::string::npos);
  }

  {
    const char *source = R"(
module top;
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
    #0 $expect(y, 1'b0);
    #0 $expect(z, 1'b1);
    #1 sel = 1'b1;
    #0 $expect(y, 1'b1);
    #0 $expect(z, 1'b0);
    #1 sel = 1'bx;
    #0 $expect(y, 1'bx);
    #0 $expect(z, 1'bx);
    #0 $finish;
  end
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<sv-mux-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
  }

  {
    const char *source = R"(
module top;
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
    #0 $expect(y, 1'b0);
    #0 $expect(z, 1'b1);
    #0 $expect(inv, 1'b1);
    #1 sel = 1'b1;
    #0 $expect(y, 1'b1);
    #0 $expect(z, 1'b0);
    #0 $finish;
  end
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<sv-const-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
  }

  {
    const char *source = R"(
module top;
  logic q = 1'b0;
  logic seen;

  assign seen = q;

  initial begin
    #1 q <= 1'b1;
    #0 $expect(q, 1'b1);
    #0 $expect(seen, 1'b1);
    #1 q <= 1'b0;
    #0 $expect(q, 1'b0);
    #0 $expect(seen, 1'b0);
    #0 $finish;
  end
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<sv-nba-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
  }

  {
    const char *source = R"(
module mux2(input logic sel, input logic a, input logic b, output logic y);
  assign y = sel ? a : b;
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<sv-port-test>");
    assert(parsed.ok());

    parsed.program.scheduled.push_back(
        x4sv::Action{x4sv::ActionKind::SetSignal, 0, x4sv::Region::Active, "a",
                     *x4sv::LogicVector::parse("1"), "", 0, 0, 0});
    parsed.program.scheduled.push_back(
        x4sv::Action{x4sv::ActionKind::SetSignal, 0, x4sv::Region::Active, "b",
                     *x4sv::LogicVector::parse("0"), "", 0, 0, 0});
    parsed.program.scheduled.push_back(
        x4sv::Action{x4sv::ActionKind::SetSignal, 0, x4sv::Region::Active,
                     "sel", *x4sv::LogicVector::parse("1"), "", 0, 0, 0});
    parsed.program.scheduled.push_back(
        x4sv::Action{x4sv::ActionKind::Expect, 0, x4sv::Region::Observed, "y",
                     *x4sv::LogicVector::parse("1"), "", 0, 0, 0});
    parsed.program.runUntil = 0;

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(result.ok());
  }

  {
    const char *design = R"(
module mux2(input logic sel, input logic a, input logic b, output logic y);
  assign y = sel ? a : b;
endmodule
)";
    const char *bench = R"(
signal unused 0
at 0 active set a 1
at 0 active set b 0
at 0 active set sel 0
expect 0 observed y 0
at 1 active set sel 1
expect 1 observed y 1
run 1
)";
    std::istringstream designInput(design);
    std::istringstream benchInput(bench);
    x4sv::SvSubsetParser svParser;
    x4sv::Parser scriptParser;
    auto parsedDesign = svParser.parse(designInput, "<design>");
    auto parsedBench = scriptParser.parse(benchInput, "<bench>");
    assert(parsedDesign.ok());
    assert(parsedBench.ok());
    parsedDesign.program.append(parsedBench.program);

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsedDesign.program, out, err);
    assert(result.ok());
  }

  {
    const char *design = R"(
module a(input logic sig);
endmodule
module b(input logic sig);
endmodule
)";
    std::istringstream input(design);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<duplicate-port-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    auto result = simulator.run(parsed.program, out, err);
    assert(!result.ok());
    assert(result.diagnostics.front().find("duplicate signal") !=
           std::string::npos);
  }

  {
    const char *source = R"(
module mux2(input logic sel, input logic a, input logic b, output logic y);
  logic nsel;
  assign nsel = ~sel;
  assign y = nsel ? a : b;
endmodule

module top;
  logic sel = 1'b0;
  logic a = 1'b1;
  logic b = 1'b0;
  logic y;

  mux2 u_mux(.sel(sel), .a(a), .b(b), .y(y));

  initial begin
    #0 $expect(y, 1'b1);
    #1 sel = 1'b1;
    #0 $expect(y, 1'b0);
    #0 $finish;
  end
endmodule
)";
    std::istringstream input(source);
    x4sv::SvSubsetParser parser;
    auto parsed = parser.parse(input, "<instance-test>");
    assert(parsed.ok());

    std::ostringstream out;
    std::ostringstream err;
    x4sv::Simulator simulator;
    const auto path =
        std::filesystem::temp_directory_path() / "x4svsim_instance_test.vcd";
    x4sv::RunOptions options;
    options.vcdPath = path;
    auto result = simulator.run(parsed.program, out, err, options);
    assert(result.ok());

    std::ifstream vcd(path);
    std::stringstream contents;
    contents << vcd.rdbuf();
    assert(contents.str().find("$scope module u_mux $end") !=
           std::string::npos);
    assert(contents.str().find(" nsel $end") != std::string::npos);
    assert(contents.str().find(" u_mux$nsel ") == std::string::npos);
    std::filesystem::remove(path);
  }

  return 0;
}
