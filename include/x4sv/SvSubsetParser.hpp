#pragma once

#include <istream>
#include <string>

#include "x4sv/Parser.hpp"

namespace x4sv {

class SvSubsetParser {
public:
  ParseResult parse(std::istream &input, const std::string &sourceName) const;
};

} // namespace x4sv
