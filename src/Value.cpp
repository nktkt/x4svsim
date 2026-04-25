#include "x4sv/Value.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace x4sv {

char toChar(LogicState state) {
  switch (state) {
  case LogicState::Zero:
    return '0';
  case LogicState::One:
    return '1';
  case LogicState::X:
    return 'x';
  case LogicState::Z:
    return 'z';
  }
  return 'x';
}

std::optional<LogicState> parseLogicState(char c) {
  switch (static_cast<char>(std::tolower(static_cast<unsigned char>(c)))) {
  case '0':
    return LogicState::Zero;
  case '1':
    return LogicState::One;
  case 'x':
    return LogicState::X;
  case 'z':
    return LogicState::Z;
  default:
    return std::nullopt;
  }
}

LogicVector::LogicVector(std::vector<LogicState> bits)
    : bits_(std::move(bits)) {}

std::optional<LogicVector> LogicVector::parse(std::string text) {
  if (text.empty()) {
    return std::nullopt;
  }

  const auto quote = text.find('\'');
  if (quote != std::string::npos) {
    if (quote + 2 >= text.size()) {
      return std::nullopt;
    }
    const char base = static_cast<char>(
        std::tolower(static_cast<unsigned char>(text[quote + 1])));
    if (base != 'b') {
      return std::nullopt;
    }
    text = text.substr(quote + 2);
  }

  text.erase(std::remove(text.begin(), text.end(), '_'), text.end());
  std::vector<LogicState> bits;
  bits.reserve(text.size());
  for (char c : text) {
    auto state = parseLogicState(c);
    if (!state) {
      return std::nullopt;
    }
    bits.push_back(*state);
  }
  return LogicVector(std::move(bits));
}

std::string LogicVector::toString() const {
  std::string result;
  result.reserve(bits_.size());
  for (LogicState bit : bits_) {
    result.push_back(toChar(bit));
  }
  return result;
}

} // namespace x4sv
