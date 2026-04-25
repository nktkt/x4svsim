#include "x4sv/Parser.hpp"
#include "x4sv/Simulator.hpp"
#include "x4sv/Version.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

void printHelp(std::ostream &out) {
  out << x4sv::kProductName << " " << x4sv::kVersion << "\n"
      << "Usage:\n"
      << "  x4svsim run <file>... [--trace] [--vcd <file>]\n"
      << "  x4svsim --help\n\n"
      << "MVP script commands:\n"
      << "  signal <name> <value>\n"
      << "  comb <dst> = <src> | not <src> | and|or|xor <lhs> <rhs>\n"
      << "  comb <dst> = mux <sel> <true> <false>\n"
      << "  dff <dst> = <src> on posedge <clock>\n"
      << "  at <time> <region> set <name> <value>\n"
      << "  at <time> <region> display \"message {signal} {time}\"\n"
      << "  expect <time> <region> <name> <value>\n"
      << "  tick <signal> <start> <period> <count>\n"
      << "  run <time>\n\n"
      << "Files ending in .sv/.svh use the SystemVerilog subset frontend.\n";
}

} // namespace

int main(int argc, char **argv) {
  if (argc == 1 || std::string(argv[1]) == "--help" ||
      std::string(argv[1]) == "-h") {
    printHelp(std::cout);
    return argc == 1 ? 1 : 0;
  }

  if (std::string(argv[1]) != "run" || argc < 3) {
    printHelp(std::cerr);
    return 1;
  }

  x4sv::RunOptions options;
  std::vector<std::filesystem::path> inputs;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--trace") {
      options.trace = true;
    } else if (arg == "--vcd") {
      if (i + 1 >= argc) {
        std::cerr << "--vcd requires a path\n";
        return 1;
      }
      options.vcdPath = argv[++i];
    } else if (!arg.empty() && arg[0] == '-') {
      std::cerr << "unknown option `" << arg << "`\n";
      return 1;
    } else {
      inputs.emplace_back(arg);
    }
  }

  if (inputs.empty()) {
    std::cerr << "no input files\n";
    return 1;
  }

  x4sv::Parser parser;
  auto parsed = parser.parseFiles(inputs);
  if (!parsed.ok()) {
    std::cerr << parsed.error << '\n';
    return 1;
  }

  x4sv::Simulator simulator;
  const auto result =
      simulator.run(parsed.program, std::cout, std::cerr, options);
  return result.ok() ? 0 : 2;
}
