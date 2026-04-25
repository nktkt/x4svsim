#include "x4sv/Rtl.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

namespace x4sv {

namespace {

LogicState unknownAsX(LogicState state) {
  return state == LogicState::Z ? LogicState::X : state;
}

LogicState notBit(LogicState state) {
  switch (unknownAsX(state)) {
  case LogicState::Zero:
    return LogicState::One;
  case LogicState::One:
    return LogicState::Zero;
  case LogicState::X:
  case LogicState::Z:
    return LogicState::X;
  }
  return LogicState::X;
}

LogicState andBit(LogicState lhs, LogicState rhs) {
  lhs = unknownAsX(lhs);
  rhs = unknownAsX(rhs);
  if (lhs == LogicState::Zero || rhs == LogicState::Zero) {
    return LogicState::Zero;
  }
  if (lhs == LogicState::One && rhs == LogicState::One) {
    return LogicState::One;
  }
  return LogicState::X;
}

LogicState orBit(LogicState lhs, LogicState rhs) {
  lhs = unknownAsX(lhs);
  rhs = unknownAsX(rhs);
  if (lhs == LogicState::One || rhs == LogicState::One) {
    return LogicState::One;
  }
  if (lhs == LogicState::Zero && rhs == LogicState::Zero) {
    return LogicState::Zero;
  }
  return LogicState::X;
}

LogicState xorBit(LogicState lhs, LogicState rhs) {
  lhs = unknownAsX(lhs);
  rhs = unknownAsX(rhs);
  if ((lhs == LogicState::Zero || lhs == LogicState::One) &&
      (rhs == LogicState::Zero || rhs == LogicState::One)) {
    return lhs == rhs ? LogicState::Zero : LogicState::One;
  }
  return LogicState::X;
}

std::optional<LogicVector>
binaryVectorOp(const LogicVector &lhs, const LogicVector &rhs,
               LogicState (*op)(LogicState, LogicState)) {
  if (lhs.empty() || rhs.empty()) {
    return std::nullopt;
  }

  const std::size_t width = std::max(lhs.width(), rhs.width());
  if (lhs.width() != width && lhs.width() != 1) {
    return std::nullopt;
  }
  if (rhs.width() != width && rhs.width() != 1) {
    return std::nullopt;
  }

  std::vector<LogicState> bits;
  bits.reserve(width);
  for (std::size_t i = 0; i < width; ++i) {
    const LogicState lbit = lhs.bits()[lhs.width() == 1 ? 0 : i];
    const LogicState rbit = rhs.bits()[rhs.width() == 1 ? 0 : i];
    bits.push_back(op(lbit, rbit));
  }
  return LogicVector(std::move(bits));
}

std::optional<LogicVector> normalizeArm(const LogicVector &arm,
                                        std::size_t width) {
  if (arm.width() == width) {
    return arm;
  }
  if (arm.width() != 1) {
    return std::nullopt;
  }
  return LogicVector(std::vector<LogicState>(width, arm.bits()[0]));
}

std::string linePrefix(std::uint32_t line) {
  if (line == 0) {
    return "";
  }
  return "line " + std::to_string(line) + ": ";
}

bool isOneBitZero(const LogicVector &value) {
  return value.width() == 1 && value.bits()[0] == LogicState::Zero;
}

bool isOneBitOne(const LogicVector &value) {
  return value.width() == 1 && value.bits()[0] == LogicState::One;
}

} // namespace

void RtlNetwork::addUnary(std::string dst, UnaryOp op, std::string src,
                          std::uint32_t line) {
  comb_.push_back(CombAssign{CombAssignKind::Unary, std::move(dst),
                             std::move(src), "", "", op, BinaryOp::And, line});
}

void RtlNetwork::addBinary(std::string dst, BinaryOp op, std::string lhs,
                           std::string rhs, std::uint32_t line) {
  comb_.push_back(CombAssign{CombAssignKind::Binary, std::move(dst),
                             std::move(lhs), std::move(rhs), "", UnaryOp::Buf,
                             op, line});
}

void RtlNetwork::addMux(std::string dst, std::string select,
                        std::string whenTrue, std::string whenFalse,
                        std::uint32_t line) {
  comb_.push_back(CombAssign{CombAssignKind::Mux, std::move(dst),
                             std::move(select), std::move(whenTrue),
                             std::move(whenFalse), UnaryOp::Buf,
                             BinaryOp::And, line});
}

void RtlNetwork::addDff(std::string dst, std::string src, std::string clock,
                        std::uint32_t line) {
  clocked_.push_back(
      ClockedAssign{std::move(dst), std::move(src), std::move(clock), line});
}

void RtlNetwork::append(const RtlNetwork &other) {
  comb_.insert(comb_.end(), other.comb_.begin(), other.comb_.end());
  clocked_.insert(clocked_.end(), other.clocked_.begin(), other.clocked_.end());
}

SettleResult
RtlNetwork::settle(std::unordered_map<std::string, LogicVector> &signals,
                   std::size_t maxIterations) const {
  SettleResult result;
  bool changed = true;

  for (std::size_t iteration = 0; changed && iteration < maxIterations;
       ++iteration) {
    changed = false;

    for (const CombAssign &assign : comb_) {
      const auto lhsIt = signals.find(assign.lhs);
      if (lhsIt == signals.end()) {
        result.ok = false;
        result.error = linePrefix(assign.line) + "unknown source signal `" +
                       assign.lhs + "`";
        return result;
      }

      std::optional<LogicVector> computed;
      if (assign.kind == CombAssignKind::Unary) {
        switch (assign.unary) {
        case UnaryOp::Buf:
          computed = lhsIt->second;
          break;
        case UnaryOp::Not:
          computed = logicNot(lhsIt->second);
          break;
        }
      } else if (assign.kind == CombAssignKind::Binary) {
        const auto rhsIt = signals.find(assign.rhs);
        if (rhsIt == signals.end()) {
          result.ok = false;
          result.error = linePrefix(assign.line) + "unknown source signal `" +
                         assign.rhs + "`";
          return result;
        }
        switch (assign.binary) {
        case BinaryOp::And:
          computed = logicAnd(lhsIt->second, rhsIt->second);
          break;
        case BinaryOp::Or:
          computed = logicOr(lhsIt->second, rhsIt->second);
          break;
        case BinaryOp::Xor:
          computed = logicXor(lhsIt->second, rhsIt->second);
          break;
        }
      } else {
        const auto trueIt = signals.find(assign.rhs);
        if (trueIt == signals.end()) {
          result.ok = false;
          result.error = linePrefix(assign.line) + "unknown mux true signal `" +
                         assign.rhs + "`";
          return result;
        }
        const auto falseIt = signals.find(assign.alt);
        if (falseIt == signals.end()) {
          result.ok = false;
          result.error = linePrefix(assign.line) +
                         "unknown mux false signal `" + assign.alt + "`";
          return result;
        }
        computed = logicMux(lhsIt->second, trueIt->second, falseIt->second);
      }

      if (!computed) {
        result.ok = false;
        result.error = linePrefix(assign.line) + "width mismatch in comb `" +
                       assign.dst + "`";
        return result;
      }

      auto dstIt = signals.find(assign.dst);
      if (dstIt == signals.end() || dstIt->second != *computed) {
        signals[assign.dst] = *computed;
        result.changes.push_back(RtlChange{assign.dst, *computed});
        changed = true;
      }
    }
  }

  if (changed) {
    result.ok = false;
    result.error = "combinational network did not settle";
  }
  return result;
}

SettleResult RtlNetwork::applyClocked(
    std::unordered_map<std::string, LogicVector> &signals,
    const std::string &changedSignal, const std::optional<LogicVector> &oldValue,
    const LogicVector &newValue) const {
  SettleResult result;
  if (!oldValue || !isOneBitZero(*oldValue) || !isOneBitOne(newValue)) {
    return result;
  }

  for (const ClockedAssign &assign : clocked_) {
    if (assign.clock != changedSignal) {
      continue;
    }
    const auto srcIt = signals.find(assign.src);
    if (srcIt == signals.end()) {
      result.ok = false;
      result.error = linePrefix(assign.line) + "unknown dff source signal `" +
                     assign.src + "`";
      return result;
    }

    auto dstIt = signals.find(assign.dst);
    if (dstIt == signals.end() || dstIt->second != srcIt->second) {
      signals[assign.dst] = srcIt->second;
      result.changes.push_back(RtlChange{assign.dst, srcIt->second});
    }
  }
  return result;
}

LogicVector logicNot(const LogicVector &value) {
  std::vector<LogicState> bits;
  bits.reserve(value.width());
  for (LogicState bit : value.bits()) {
    bits.push_back(notBit(bit));
  }
  return LogicVector(std::move(bits));
}

std::optional<LogicVector> logicAnd(const LogicVector &lhs,
                                    const LogicVector &rhs) {
  return binaryVectorOp(lhs, rhs, andBit);
}

std::optional<LogicVector> logicOr(const LogicVector &lhs,
                                   const LogicVector &rhs) {
  return binaryVectorOp(lhs, rhs, orBit);
}

std::optional<LogicVector> logicXor(const LogicVector &lhs,
                                    const LogicVector &rhs) {
  return binaryVectorOp(lhs, rhs, xorBit);
}

std::optional<LogicVector> logicMux(const LogicVector &select,
                                    const LogicVector &whenTrue,
                                    const LogicVector &whenFalse) {
  if (select.width() != 1 || whenTrue.empty() || whenFalse.empty()) {
    return std::nullopt;
  }

  const std::size_t width = std::max(whenTrue.width(), whenFalse.width());
  auto trueArm = normalizeArm(whenTrue, width);
  auto falseArm = normalizeArm(whenFalse, width);
  if (!trueArm || !falseArm) {
    return std::nullopt;
  }

  const LogicState bit = unknownAsX(select.bits()[0]);
  if (bit == LogicState::One) {
    return trueArm;
  }
  if (bit == LogicState::Zero) {
    return falseArm;
  }

  std::vector<LogicState> bits;
  bits.reserve(width);
  for (std::size_t i = 0; i < width; ++i) {
    const LogicState trueBit = trueArm->bits()[i];
    const LogicState falseBit = falseArm->bits()[i];
    bits.push_back(trueBit == falseBit ? trueBit : LogicState::X);
  }
  return LogicVector(std::move(bits));
}

} // namespace x4sv
