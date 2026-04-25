#pragma once

#include <optional>
#include <string>
#include <vector>

namespace x4sv {

enum class LogicState : unsigned char {
  Zero,
  One,
  X,
  Z
};

[[nodiscard]] char toChar(LogicState state);
[[nodiscard]] std::optional<LogicState> parseLogicState(char c);

class LogicVector {
public:
  LogicVector() = default;
  explicit LogicVector(std::vector<LogicState> bits);

  [[nodiscard]] static std::optional<LogicVector> parse(std::string text);

  [[nodiscard]] bool empty() const { return bits_.empty(); }
  [[nodiscard]] std::size_t width() const { return bits_.size(); }
  [[nodiscard]] std::string toString() const;
  [[nodiscard]] const std::vector<LogicState> &bits() const { return bits_; }

  friend bool operator==(const LogicVector &lhs, const LogicVector &rhs) {
    return lhs.bits_ == rhs.bits_;
  }

  friend bool operator!=(const LogicVector &lhs, const LogicVector &rhs) {
    return !(lhs == rhs);
  }

private:
  std::vector<LogicState> bits_;
};

} // namespace x4sv
