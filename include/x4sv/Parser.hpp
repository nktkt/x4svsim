#pragma once

#include <filesystem>
#include <istream>
#include <string>
#include <vector>

#include "x4sv/Program.hpp"

namespace x4sv {

struct ParseResult {
  Program program;
  std::string error;

  [[nodiscard]] bool ok() const { return error.empty(); }
};

class Parser {
public:
  ParseResult parse(std::istream &input, const std::string &sourceName) const;
  ParseResult parseFile(const std::filesystem::path &path) const;
  ParseResult parseFiles(const std::vector<std::filesystem::path> &paths) const;
};

} // namespace x4sv
