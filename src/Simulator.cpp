#include "x4sv/Simulator.hpp"

#include "x4sv/VcdWriter.hpp"

#include <optional>
#include <sstream>

namespace x4sv {

namespace {

bool isInternalSignal(const std::string &name) {
  return name.find("__x4_const_") != std::string::npos;
}

void settleRtl(const Program &program, SimContext &context) {
  const auto settled = program.rtl.settle(context.signals);
  if (!settled.ok) {
    context.fail(settled.error);
    return;
  }
  for (const RtlChange &change : settled.changes) {
    context.noteSignalChange(change.name, change.value);
  }
}

void applySignalUpdate(const Program &program, SimContext &context,
                       const std::string &name, const LogicVector &value) {
  std::optional<LogicVector> oldValue;
  if (const LogicVector *current = context.findSignal(name)) {
    oldValue = *current;
  } else {
    context.fail("unknown target signal `" + name + "`");
    return;
  }

  context.setSignal(name, value);
  settleRtl(program, context);

  const auto clocked =
      program.rtl.applyClocked(context.signals, name, oldValue, value);
  if (!clocked.ok) {
    context.fail(clocked.error);
    return;
  }
  for (const RtlChange &change : clocked.changes) {
    context.noteSignalChange(change.name, change.value);
  }
  if (!clocked.changes.empty()) {
    settleRtl(program, context);
  }
}

} // namespace

void SimContext::setSignal(const std::string &name, const LogicVector &value) {
  signals[name] = value;
  noteSignalChange(name, value);
}

void SimContext::noteSignalChange(const std::string &name,
                                  const LogicVector &value) {
  if (isInternalSignal(name)) {
    return;
  }
  if (trace && out != nullptr) {
    *out << "[" << now << " " << toString(region) << "] " << name << " <= "
         << value.toString() << '\n';
  }
  if (vcd != nullptr) {
    vcd->emit(now, name, value);
  }
}

const LogicVector *SimContext::findSignal(const std::string &name) const {
  const auto it = signals.find(name);
  if (it == signals.end()) {
    return nullptr;
  }
  return &it->second;
}

void SimContext::display(const std::string &message) {
  if (out != nullptr) {
    *out << expandMessage(message) << '\n';
  }
}

void SimContext::fail(const std::string &message) {
  ++failures;
  diagnostics.push_back(message);
  if (err != nullptr) {
    *err << "error: " << message << '\n';
  }
}

std::string SimContext::expandMessage(const std::string &message) const {
  std::string result;
  for (std::size_t i = 0; i < message.size();) {
    if (message[i] != '{') {
      result.push_back(message[i++]);
      continue;
    }

    const auto close = message.find('}', i + 1);
    if (close == std::string::npos) {
      result.push_back(message[i++]);
      continue;
    }

    const std::string key = message.substr(i + 1, close - i - 1);
    if (key == "time") {
      result += std::to_string(now);
    } else if (key == "region") {
      result += toString(region);
    } else if (const LogicVector *value = findSignal(key)) {
      result += value->toString();
    } else {
      result += "{";
      result += key;
      result += "}";
    }
    i = close + 1;
  }
  return result;
}

RunResult Simulator::run(const Program &program, std::ostream &out,
                         std::ostream &err, const RunOptions &options) const {
  SimContext context;
  context.trace = options.trace;
  context.out = &out;
  context.err = &err;

  for (const Action &action : program.declarations) {
    if (context.findSignal(action.name) != nullptr) {
      context.fail("line " + std::to_string(action.line) +
                   ": duplicate signal declaration `" + action.name + "`");
      continue;
    }
    context.setSignal(action.name, action.value);
  }
  if (context.failures != 0) {
    return RunResult{context.failures, context.diagnostics};
  }

  settleRtl(program, context);
  if (context.failures != 0) {
    return RunResult{context.failures, context.diagnostics};
  }

  VcdWriter vcd;
  if (!options.vcdPath.empty()) {
    std::string error;
    if (!vcd.open(options.vcdPath, error)) {
      context.fail(error);
      return RunResult{context.failures, context.diagnostics};
    } else {
      vcd.declare(context.signals);
      for (const auto &[name, value] : context.signals) {
        vcd.emit(0, name, value);
      }
      context.vcd = &vcd;
    }
  }

  Scheduler scheduler;

  for (const Action &action : program.scheduled) {
    switch (action.kind) {
    case ActionKind::DeclareSignal:
      break;
    case ActionKind::SetSignal:
      scheduler.schedule(action.time, action.region,
                         [action, &program](SimContext &ctx) {
                           if (ctx.findSignal(action.name) == nullptr) {
                             ctx.fail("line " + std::to_string(action.line) +
                                      ": unknown target signal `" +
                                      action.name + "`");
                             return;
                           }
                           applySignalUpdate(program, ctx, action.name,
                                             action.value);
                         });
      break;
    case ActionKind::Display:
      scheduler.schedule(action.time, action.region, [action](SimContext &ctx) {
        ctx.display(action.message);
      });
      break;
    case ActionKind::Expect:
      scheduler.schedule(action.time, action.region, [action](SimContext &ctx) {
        const LogicVector *actual = ctx.findSignal(action.name);
        if (actual == nullptr) {
          ctx.fail("line " + std::to_string(action.line) + ": unknown signal `" +
                   action.name + "`");
          return;
        }
        if (*actual != action.value) {
          ctx.fail("line " + std::to_string(action.line) + ": expected `" +
                   action.name + "` to be " + action.value.toString() +
                   ", got " + actual->toString());
        }
      });
      break;
    case ActionKind::Tick: {
      bool high = true;
      const Time half = action.period / 2;
      for (std::uint64_t i = 0; i < action.count * 2; ++i) {
        Action tick = action;
        tick.kind = ActionKind::SetSignal;
        tick.time = action.time + (i * half);
        tick.value = *LogicVector::parse(high ? "1" : "0");
        scheduler.schedule(tick.time, tick.region,
                           [tick, &program](SimContext &ctx) {
                             if (ctx.findSignal(tick.name) == nullptr) {
                               ctx.fail("line " + std::to_string(tick.line) +
                                        ": unknown tick signal `" + tick.name +
                                        "`");
                               return;
                             }
                             applySignalUpdate(program, ctx, tick.name,
                                               tick.value);
                           });
        high = !high;
      }
      break;
    }
    }
  }

  scheduler.run(context, program.runUntil);
  return RunResult{context.failures, context.diagnostics};
}

} // namespace x4sv
