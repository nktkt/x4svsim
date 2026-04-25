#pragma once

#include <iosfwd>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "x4sv/Program.hpp"
#include "x4sv/Scheduler.hpp"
#include "x4sv/Value.hpp"

namespace x4sv {

class VcdWriter;


struct RunOptions {
  bool trace = false;
  std::filesystem::path vcdPath;
};

struct RunResult {
  int failures = 0;
  std::vector<std::string> diagnostics;

  [[nodiscard]] bool ok() const { return failures == 0; }
};

class SimContext {
public:
  Time now = 0;
  Region region = Region::Active;
  bool trace = false;
  std::ostream *out = nullptr;
  std::ostream *err = nullptr;
  VcdWriter *vcd = nullptr;
  int failures = 0;
  std::vector<std::string> diagnostics;
  std::unordered_map<std::string, LogicVector> signals;

  void setSignal(const std::string &name, const LogicVector &value);
  void noteSignalChange(const std::string &name, const LogicVector &value);
  [[nodiscard]] const LogicVector *findSignal(const std::string &name) const;
  void display(const std::string &message);
  void fail(const std::string &message);

private:
  [[nodiscard]] std::string expandMessage(const std::string &message) const;
};

class Simulator {
public:
  RunResult run(const Program &program, std::ostream &out, std::ostream &err,
                const RunOptions &options = {}) const;
};

} // namespace x4sv
