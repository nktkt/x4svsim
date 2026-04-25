#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "x4sv/Value.hpp"

namespace x4sv {

enum class UnaryOp {
  Buf,
  Not
};

enum class BinaryOp {
  And,
  Or,
  Xor
};

enum class CombAssignKind {
  Unary,
  Binary,
  Mux
};

struct RtlChange {
  std::string name;
  LogicVector value;
};

struct CombAssign {
  CombAssignKind kind = CombAssignKind::Unary;
  std::string dst;
  std::string lhs;
  std::string rhs;
  std::string alt;
  UnaryOp unary = UnaryOp::Buf;
  BinaryOp binary = BinaryOp::And;
  std::uint32_t line = 0;
};

struct ClockedAssign {
  std::string dst;
  std::string src;
  std::string clock;
  std::uint32_t line = 0;
};

struct SettleResult {
  bool ok = true;
  std::string error;
  std::vector<RtlChange> changes;
};

class RtlNetwork {
public:
  void addUnary(std::string dst, UnaryOp op, std::string src,
                std::uint32_t line = 0);
  void addBinary(std::string dst, BinaryOp op, std::string lhs, std::string rhs,
                 std::uint32_t line = 0);
  void addMux(std::string dst, std::string select, std::string whenTrue,
              std::string whenFalse, std::uint32_t line = 0);
  void addDff(std::string dst, std::string src, std::string clock,
              std::uint32_t line = 0);
  void append(const RtlNetwork &other);

  [[nodiscard]] bool empty() const {
    return comb_.empty() && clocked_.empty();
  }
  [[nodiscard]] const std::vector<CombAssign> &comb() const { return comb_; }
  [[nodiscard]] const std::vector<ClockedAssign> &clocked() const {
    return clocked_;
  }

  SettleResult settle(std::unordered_map<std::string, LogicVector> &signals,
                      std::size_t maxIterations = 64) const;
  SettleResult applyClocked(
      std::unordered_map<std::string, LogicVector> &signals,
      const std::string &changedSignal, const std::optional<LogicVector> &oldValue,
      const LogicVector &newValue) const;

private:
  std::vector<CombAssign> comb_;
  std::vector<ClockedAssign> clocked_;
};

[[nodiscard]] LogicVector logicNot(const LogicVector &value);
[[nodiscard]] std::optional<LogicVector> logicAnd(const LogicVector &lhs,
                                                  const LogicVector &rhs);
[[nodiscard]] std::optional<LogicVector> logicOr(const LogicVector &lhs,
                                                 const LogicVector &rhs);
[[nodiscard]] std::optional<LogicVector> logicXor(const LogicVector &lhs,
                                                  const LogicVector &rhs);
[[nodiscard]] std::optional<LogicVector> logicMux(const LogicVector &select,
                                                  const LogicVector &whenTrue,
                                                  const LogicVector &whenFalse);

} // namespace x4sv
