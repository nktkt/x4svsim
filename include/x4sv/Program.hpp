#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "x4sv/Scheduler.hpp"
#include "x4sv/Rtl.hpp"
#include "x4sv/Value.hpp"

namespace x4sv {

enum class ActionKind {
  DeclareSignal,
  SetSignal,
  Display,
  Expect,
  Tick
};

struct Action {
  ActionKind kind = ActionKind::Display;
  Time time = 0;
  Region region = Region::Active;
  std::string name;
  LogicVector value;
  std::string message;
  Time period = 0;
  std::uint64_t count = 0;
  std::uint32_t line = 0;
};

struct Program {
  std::vector<Action> declarations;
  std::vector<Action> scheduled;
  RtlNetwork rtl;
  Time runUntil = 0;

  void append(const Program &other) {
    declarations.insert(declarations.end(), other.declarations.begin(),
                        other.declarations.end());
    scheduled.insert(scheduled.end(), other.scheduled.begin(),
                     other.scheduled.end());
    rtl.append(other.rtl);
    if (other.runUntil > runUntil) {
      runUntil = other.runUntil;
    }
  }
};

} // namespace x4sv
