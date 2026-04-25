#pragma once

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "x4sv/Scheduler.hpp"
#include "x4sv/Value.hpp"

namespace x4sv {

struct VcdNode {
  std::vector<std::string> signals;
  std::map<std::string, VcdNode> children;
};

class VcdWriter {
public:
  bool open(const std::filesystem::path &path, std::string &error);
  void declare(const std::unordered_map<std::string, LogicVector> &signals);
  void emit(Time time, const std::string &name, const LogicVector &value);
  [[nodiscard]] bool isOpen() const { return output_.is_open(); }

private:
  static std::string makeId(std::size_t index);
  static std::string sanitizeName(const std::string &name);
  void emitDeclarations(
      const VcdNode &node,
      const std::unordered_map<std::string, LogicVector> &signals);

  std::ofstream output_;
  std::unordered_map<std::string, std::string> ids_;
  bool declared_ = false;
  Time lastTime_ = static_cast<Time>(-1);
};

} // namespace x4sv
