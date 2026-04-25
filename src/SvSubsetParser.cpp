#include "x4sv/SvSubsetParser.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace x4sv {

namespace {

struct ModuleDef {
  std::string name;
  std::string internalPrefix;
  std::vector<std::string> ports;
  Program program;
  bool hasInitial = false;
  std::uint64_t nextConstant = 0;
};

std::string sanitizeInternalName(std::string text) {
  for (char &c : text) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
      c = '_';
    }
  }
  return text;
}

ModuleDef makeModule(std::string name, const std::string &sourceName) {
  ModuleDef module;
  module.name = std::move(name);
  module.internalPrefix =
      sanitizeInternalName(sourceName + "_" + module.name);
  return module;
}

std::string trim(const std::string &text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    return "";
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

std::string stripLineComment(const std::string &line) {
  bool inQuote = false;
  for (std::size_t i = 0; i + 1 < line.size(); ++i) {
    if (line[i] == '"') {
      inQuote = !inQuote;
    }
    if (!inQuote && line[i] == '/' && line[i + 1] == '/') {
      return line.substr(0, i);
    }
  }
  return line;
}

ParseResult errorAt(const std::string &source, std::uint32_t line,
                    const std::string &message) {
  ParseResult result;
  result.error = source + ":" + std::to_string(line) + ": " + message;
  return result;
}

bool parseTime(const std::string &text, Time &time) {
  try {
    std::size_t pos = 0;
    const auto parsed = std::stoull(text, &pos, 10);
    if (pos != text.size()) {
      return false;
    }
    time = static_cast<Time>(parsed);
    return true;
  } catch (...) {
    return false;
  }
}

LogicVector unknownVector(std::size_t width) {
  return LogicVector(std::vector<LogicState>(width, LogicState::X));
}

bool parseWidth(const std::string &range, std::size_t &width) {
  if (range.empty()) {
    width = 1;
    return true;
  }

  static const std::regex pattern(R"(\[\s*(\d+)\s*:\s*(\d+)\s*\])");
  std::smatch match;
  if (!std::regex_match(range, match, pattern)) {
    return false;
  }

  const auto lhs = static_cast<int>(std::stoi(match[1].str()));
  const auto rhs = static_cast<int>(std::stoi(match[2].str()));
  width = static_cast<std::size_t>(std::abs(lhs - rhs) + 1);
  return true;
}

bool isIdentifier(const std::string &text) {
  static const std::regex pattern(R"([A-Za-z_][A-Za-z0-9_$]*)");
  return std::regex_match(text, pattern);
}

std::optional<std::string> materializeOperand(ModuleDef &module,
                                              const std::string &operand,
                                              std::uint32_t line) {
  if (isIdentifier(operand)) {
    return operand;
  }

  const auto value = LogicVector::parse(operand);
  if (!value) {
    return std::nullopt;
  }

  const std::string name = "__x4_const_" + module.internalPrefix + "_" +
                           std::to_string(line) + "_" +
                           std::to_string(module.nextConstant++);
  module.program.declarations.push_back(
      Action{ActionKind::DeclareSignal, 0, Region::Active, name, *value, "", 0,
             0, line});
  return name;
}

std::string removeSpaces(const std::string &text) {
  std::string result;
  result.reserve(text.size());
  for (char c : text) {
    if (!std::isspace(static_cast<unsigned char>(c))) {
      result.push_back(c);
    }
  }
  return result;
}

bool addMuxExpression(ModuleDef &module, const std::string &dst,
                      const std::string &selectExpr,
                      const std::string &trueExpr,
                      const std::string &falseExpr, std::uint32_t line) {
  auto select = materializeOperand(module, selectExpr, line);
  auto whenTrue = materializeOperand(module, trueExpr, line);
  auto whenFalse = materializeOperand(module, falseExpr, line);
  if (!select || !whenTrue || !whenFalse) {
    return false;
  }
  module.program.rtl.addMux(dst, *select, *whenTrue, *whenFalse, line);
  return true;
}

bool parseAssignExpression(ModuleDef &module, const std::string &dst,
                           const std::string &expr, std::uint32_t line) {
  const std::string compact = removeSpaces(expr);
  if (compact.empty()) {
    return false;
  }

  const auto question = compact.find('?');
  if (question != std::string::npos) {
    const auto colon = compact.find(':', question + 1);
    if (colon == std::string::npos) {
      return false;
    }
    const std::string select = compact.substr(0, question);
    const std::string whenTrue = compact.substr(question + 1, colon - question - 1);
    const std::string whenFalse = compact.substr(colon + 1);
    return addMuxExpression(module, dst, select, whenTrue, whenFalse, line);
  }

  if (compact[0] == '~') {
    auto src = materializeOperand(module, compact.substr(1), line);
    if (!src) {
      return false;
    }
    module.program.rtl.addUnary(dst, UnaryOp::Not, *src, line);
    return true;
  }

  for (char op : std::string("&|^")) {
    const auto pos = compact.find(op);
    if (pos == std::string::npos) {
      continue;
    }
    const std::string lhs = compact.substr(0, pos);
    const std::string rhs = compact.substr(pos + 1);
    auto lhsOperand = materializeOperand(module, lhs, line);
    auto rhsOperand = materializeOperand(module, rhs, line);
    if (!lhsOperand || !rhsOperand) {
      return false;
    }
    switch (op) {
    case '&':
      module.program.rtl.addBinary(dst, BinaryOp::And, *lhsOperand, *rhsOperand,
                                   line);
      break;
    case '|':
      module.program.rtl.addBinary(dst, BinaryOp::Or, *lhsOperand, *rhsOperand,
                                   line);
      break;
    case '^':
      module.program.rtl.addBinary(dst, BinaryOp::Xor, *lhsOperand, *rhsOperand,
                                   line);
      break;
    default:
      return false;
    }
    return true;
  }

  auto src = materializeOperand(module, compact, line);
  if (!src) {
    return false;
  }
  module.program.rtl.addUnary(dst, UnaryOp::Buf, *src, line);
  return true;
}

bool parseDelayedPrefix(const std::string &line, Time &delay,
                        std::string &statement) {
  static const std::regex pattern(R"(^#\s*(\d+)\s+(.+)$)");
  std::smatch match;
  if (!std::regex_match(line, match, pattern)) {
    return false;
  }
  if (!parseTime(match[1].str(), delay)) {
    return false;
  }
  statement = trim(match[2].str());
  return true;
}

std::string unquote(const std::string &text) {
  if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
    return text.substr(1, text.size() - 2);
  }
  return text;
}

void bumpRunUntil(Program &program, Time time) {
  if (time > program.runUntil) {
    program.runUntil = time;
  }
}

void addSignalDeclaration(Program &program, const std::string &name,
                          std::size_t width, std::uint32_t line) {
  program.declarations.push_back(
      Action{ActionKind::DeclareSignal, 0, Region::Active, name,
             unknownVector(width), "", 0, 0, line});
}

std::vector<std::string> splitCommaList(const std::string &text) {
  std::vector<std::string> items;
  std::string current;
  int bracketDepth = 0;
  int parenDepth = 0;
  for (char c : text) {
    if (c == '[') {
      ++bracketDepth;
    } else if (c == ']') {
      --bracketDepth;
    } else if (c == '(') {
      ++parenDepth;
    } else if (c == ')') {
      --parenDepth;
    }
    if (c == ',' && bracketDepth == 0 && parenDepth == 0) {
      items.push_back(trim(current));
      current.clear();
      continue;
    }
    current.push_back(c);
  }
  if (!trim(current).empty()) {
    items.push_back(trim(current));
  }
  return items;
}

bool parsePortList(ModuleDef &module, const std::string &ports,
                   std::uint32_t line, std::string &error) {
  if (trim(ports).empty()) {
    return true;
  }

  static const std::regex portPattern(
      R"(^(?:input|output|inout)\s+(?:(?:logic|wire|reg)\s+)?(\[[^\]]+\])?\s*([A-Za-z_][A-Za-z0-9_$]*)\s*$)");

  for (const std::string &port : splitCommaList(ports)) {
    std::smatch match;
    if (!std::regex_match(port, match, portPattern)) {
      error = "unsupported module port `" + port + "`";
      return false;
    }
    std::size_t width = 1;
    if (!parseWidth(match[1].str(), width)) {
      error = "invalid port range";
      return false;
    }
    const std::string name = match[2].str();
    module.ports.push_back(name);
    addSignalDeclaration(module.program, name, width, line);
  }
  return true;
}

bool parseInstanceConnections(
    const std::string &text, std::unordered_map<std::string, std::string> &ports,
    std::string &error) {
  static const std::regex connectionPattern(
      R"(^\.\s*([A-Za-z_][A-Za-z0-9_$]*)\s*\(\s*([A-Za-z_][A-Za-z0-9_$]*)\s*\)\s*$)");

  for (const std::string &connection : splitCommaList(text)) {
    std::smatch match;
    if (!std::regex_match(connection, match, connectionPattern)) {
      error = "unsupported instance connection `" + connection + "`";
      return false;
    }
    ports[match[1].str()] = match[2].str();
  }
  return true;
}

std::string mapSignal(const std::unordered_map<std::string, std::string> &ports,
                      const std::string &instanceName,
                      const std::string &localName) {
  const auto it = ports.find(localName);
  if (it != ports.end()) {
    return it->second;
  }
  return instanceName + "$" + localName;
}

void appendMappedAction(Program &dst, const Action &action,
                        const std::unordered_map<std::string, std::string> &ports,
                        const std::string &instanceName) {
  Action mapped = action;
  if (!mapped.name.empty()) {
    mapped.name = mapSignal(ports, instanceName, mapped.name);
  }
  dst.scheduled.push_back(std::move(mapped));
}

void appendInstance(Program &dst, const ModuleDef &module,
                    const std::string &instanceName,
                    const std::unordered_map<std::string, std::string> &ports) {
  std::unordered_set<std::string> portNames(module.ports.begin(),
                                           module.ports.end());

  for (const Action &declaration : module.program.declarations) {
    if (portNames.contains(declaration.name)) {
      continue;
    }
    Action mapped = declaration;
    mapped.name = mapSignal(ports, instanceName, mapped.name);
    dst.declarations.push_back(std::move(mapped));
  }

  for (const CombAssign &comb : module.program.rtl.comb()) {
    switch (comb.kind) {
    case CombAssignKind::Unary:
      dst.rtl.addUnary(mapSignal(ports, instanceName, comb.dst), comb.unary,
                       mapSignal(ports, instanceName, comb.lhs), comb.line);
      break;
    case CombAssignKind::Binary:
      dst.rtl.addBinary(mapSignal(ports, instanceName, comb.dst), comb.binary,
                        mapSignal(ports, instanceName, comb.lhs),
                        mapSignal(ports, instanceName, comb.rhs), comb.line);
      break;
    case CombAssignKind::Mux:
      dst.rtl.addMux(mapSignal(ports, instanceName, comb.dst),
                     mapSignal(ports, instanceName, comb.lhs),
                     mapSignal(ports, instanceName, comb.rhs),
                     mapSignal(ports, instanceName, comb.alt), comb.line);
      break;
    }
  }

  for (const ClockedAssign &clocked : module.program.rtl.clocked()) {
    dst.rtl.addDff(mapSignal(ports, instanceName, clocked.dst),
                   mapSignal(ports, instanceName, clocked.src),
                   mapSignal(ports, instanceName, clocked.clock), clocked.line);
  }

  for (const Action &action : module.program.scheduled) {
    appendMappedAction(dst, action, ports, instanceName);
  }

  if (module.program.runUntil > dst.runUntil) {
    dst.runUntil = module.program.runUntil;
  }
}

} // namespace

ParseResult SvSubsetParser::parse(std::istream &input,
                                  const std::string &sourceName) const {
  ParseResult result;
  std::string line;
  std::uint32_t lineNo = 0;
  std::unordered_map<std::string, ModuleDef> modules;
  std::unordered_set<std::string> instantiatedModules;
  std::optional<ModuleDef> currentModule;
  bool inInitial = false;
  bool inAlwaysComb = false;
  Time initialTime = 0;
  bool hasExplicitFinish = false;

  static const std::regex modulePattern(
      R"(^module\s+([A-Za-z_][A-Za-z0-9_$]*)\s*;\s*$)");
  static const std::regex moduleWithPortsPattern(
      R"(^module\s+([A-Za-z_][A-Za-z0-9_$]*)\s*\((.*)\)\s*;\s*$)");
  static const std::regex logicPattern(
      R"(^(?:logic|wire|reg)\s*(\[[^\]]+\])?\s*([A-Za-z_][A-Za-z0-9_$]*)(?:\s*=\s*([^;]+))?\s*;\s*$)");
  static const std::regex assignPattern(
      R"(^assign\s+([A-Za-z_][A-Za-z0-9_$]*)\s*=\s*([^;]+)\s*;\s*$)");
  static const std::regex alwaysFfPattern(
      R"(^always_ff\s*@\s*\(\s*posedge\s+([A-Za-z_][A-Za-z0-9_$]*)\s*\)\s*([A-Za-z_][A-Za-z0-9_$]*)\s*<=\s*([A-Za-z_][A-Za-z0-9_$]*)\s*;\s*$)");
  static const std::regex blockingAssignPattern(
      R"(^([A-Za-z_][A-Za-z0-9_$]*)\s*=\s*([^;]+)\s*;\s*$)");
  static const std::regex nonblockingAssignPattern(
      R"(^([A-Za-z_][A-Za-z0-9_$]*)\s*<=\s*([^;]+)\s*;\s*$)");
  static const std::regex alwaysCombIfPattern(
      R"(^if\s*\(\s*([^)]+)\s*\)\s*([A-Za-z_][A-Za-z0-9_$]*)\s*=\s*([^;]+)\s*;\s*else\s*([A-Za-z_][A-Za-z0-9_$]*)\s*=\s*([^;]+)\s*;\s*$)");
  static const std::regex displayPattern(R"(^\$display\s*\((.*)\)\s*;\s*$)");
  static const std::regex expectPattern(
      R"(^\$expect\s*\(\s*([A-Za-z_][A-Za-z0-9_$]*)\s*,\s*([^)]+)\)\s*;\s*$)");
  static const std::regex instancePattern(
      R"(^([A-Za-z_][A-Za-z0-9_$]*)\s+([A-Za-z_][A-Za-z0-9_$]*)\s*\((.*)\)\s*;\s*$)");

  std::smatch match;
  while (std::getline(input, line)) {
    ++lineNo;
    line = trim(stripLineComment(line));
    if (line.empty()) {
      continue;
    }

    if (std::regex_match(line, match, moduleWithPortsPattern)) {
      if (currentModule || inInitial || inAlwaysComb) {
        return errorAt(sourceName, lineNo, "nested modules are unsupported");
      }
      currentModule = makeModule(match[1].str(), sourceName);
      std::string error;
      if (!parsePortList(*currentModule, match[2].str(), lineNo, error)) {
        return errorAt(sourceName, lineNo, error);
      }
      continue;
    }

    if (std::regex_match(line, match, modulePattern)) {
      if (currentModule || inInitial || inAlwaysComb) {
        return errorAt(sourceName, lineNo, "nested modules are unsupported");
      }
      currentModule = makeModule(match[1].str(), sourceName);
      continue;
    }

    if (line == "endmodule") {
      if (!currentModule || inInitial || inAlwaysComb) {
        return errorAt(sourceName, lineNo, "`endmodule` without open module");
      }
      if (modules.contains(currentModule->name)) {
        return errorAt(sourceName, lineNo,
                       "duplicate module `" + currentModule->name + "`");
      }
      modules[currentModule->name] = std::move(*currentModule);
      currentModule.reset();
      continue;
    }

    if (!currentModule) {
      return errorAt(sourceName, lineNo, "statement outside module");
    }

    if (line == "initial begin") {
      if (inInitial || inAlwaysComb) {
        return errorAt(sourceName, lineNo, "nested blocks are unsupported");
      }
      inInitial = true;
      initialTime = 0;
      currentModule->hasInitial = true;
      continue;
    }

    if (line == "always_comb begin") {
      if (inInitial || inAlwaysComb) {
        return errorAt(sourceName, lineNo, "nested blocks are unsupported");
      }
      inAlwaysComb = true;
      continue;
    }

    if (line == "end") {
      if (!inInitial && !inAlwaysComb) {
        return errorAt(sourceName, lineNo, "`end` without an open block");
      }
      if (inInitial) {
        inInitial = false;
      } else {
        inAlwaysComb = false;
      }
      continue;
    }

    if (inAlwaysComb) {
      if (std::regex_match(line, match, alwaysCombIfPattern)) {
        if (match[2].str() != match[4].str()) {
          return errorAt(sourceName, lineNo,
                         "always_comb if/else must assign the same destination");
        }
        if (!addMuxExpression(*currentModule, match[2].str(), match[1].str(),
                              match[3].str(), match[5].str(), lineNo)) {
          return errorAt(sourceName, lineNo,
                         "unsupported always_comb if/else expression");
        }
        continue;
      }

      if (std::regex_match(line, match, blockingAssignPattern)) {
        if (!parseAssignExpression(*currentModule, match[1].str(),
                                   match[2].str(), lineNo)) {
          return errorAt(sourceName, lineNo,
                         "unsupported always_comb assignment expression");
        }
        continue;
      }

      return errorAt(sourceName, lineNo, "unsupported always_comb statement");
    }

    if (!inInitial) {
      if (std::regex_match(line, match, logicPattern)) {
        std::size_t width = 1;
        if (!parseWidth(match[1].str(), width)) {
          return errorAt(sourceName, lineNo, "invalid packed range");
        }
        LogicVector value = unknownVector(width);
        if (match[3].matched) {
          const auto parsed = LogicVector::parse(trim(match[3].str()));
          if (!parsed) {
            return errorAt(sourceName, lineNo, "invalid 4-state initializer");
          }
          value = *parsed;
        }
        currentModule->program.declarations.push_back(Action{
            ActionKind::DeclareSignal, 0, Region::Active, match[2].str(), value,
            "", 0, 0, lineNo});
        continue;
      }

      if (std::regex_match(line, match, assignPattern)) {
        if (!parseAssignExpression(*currentModule, match[1].str(),
                                   match[2].str(), lineNo)) {
          return errorAt(sourceName, lineNo, "unsupported assign expression");
        }
        continue;
      }

      if (std::regex_match(line, match, alwaysFfPattern)) {
        currentModule->program.rtl.addDff(match[2].str(), match[3].str(),
                                          match[1].str(), lineNo);
        continue;
      }

      if (std::regex_match(line, match, instancePattern)) {
        const std::string moduleName = match[1].str();
        const std::string instanceName = match[2].str();
        const auto moduleIt = modules.find(moduleName);
        if (moduleIt == modules.end()) {
          return errorAt(sourceName, lineNo,
                         "unknown module instance type `" + moduleName + "`");
        }
        std::unordered_map<std::string, std::string> connections;
        std::string error;
        if (!parseInstanceConnections(match[3].str(), connections, error)) {
          return errorAt(sourceName, lineNo, error);
        }
        for (const std::string &port : moduleIt->second.ports) {
          if (!connections.contains(port)) {
            return errorAt(sourceName, lineNo,
                           "missing connection for port `" + port + "`");
          }
        }
        instantiatedModules.insert(moduleName);
        appendInstance(currentModule->program, moduleIt->second, instanceName,
                       connections);
        continue;
      }

      return errorAt(sourceName, lineNo, "unsupported SystemVerilog subset line");
    }

    Time delay = 0;
    std::string statement;
    if (!parseDelayedPrefix(line, delay, statement)) {
      return errorAt(sourceName, lineNo,
                     "initial statements must start with #<delay>");
    }
    initialTime += delay;
    bumpRunUntil(currentModule->program, initialTime);

    if (statement == "$finish;") {
      currentModule->program.runUntil = initialTime;
      hasExplicitFinish = true;
      continue;
    }

    if (std::regex_match(statement, match, nonblockingAssignPattern)) {
      const auto value = LogicVector::parse(trim(match[2].str()));
      if (!value) {
        return errorAt(sourceName, lineNo,
                       "invalid procedural nonblocking assignment value");
      }
      currentModule->program.scheduled.push_back(
          Action{ActionKind::SetSignal, initialTime, Region::NBA,
                 match[1].str(), *value, "", 0, 0, lineNo});
      continue;
    }

    if (std::regex_match(statement, match, blockingAssignPattern)) {
      const auto value = LogicVector::parse(trim(match[2].str()));
      if (!value) {
        return errorAt(sourceName, lineNo, "invalid procedural assignment value");
      }
      currentModule->program.scheduled.push_back(
          Action{ActionKind::SetSignal, initialTime, Region::Active,
                 match[1].str(), *value, "", 0, 0, lineNo});
      continue;
    }

    if (std::regex_match(statement, match, displayPattern)) {
      currentModule->program.scheduled.push_back(
          Action{ActionKind::Display, initialTime, Region::Postponed, "", {},
                 unquote(trim(match[1].str())), 0, 0, lineNo});
      continue;
    }

    if (std::regex_match(statement, match, expectPattern)) {
      const auto value = LogicVector::parse(trim(match[2].str()));
      if (!value) {
        return errorAt(sourceName, lineNo, "invalid $expect value");
      }
      currentModule->program.scheduled.push_back(
          Action{ActionKind::Expect, initialTime, Region::Observed,
                 match[1].str(), *value, "", 0, 0, lineNo});
      continue;
    }

    return errorAt(sourceName, lineNo, "unsupported initial statement");
  }

  if (currentModule || inInitial || inAlwaysComb) {
    return errorAt(sourceName, lineNo, "unterminated block");
  }

  for (const auto &[name, module] : modules) {
    if (module.hasInitial || !instantiatedModules.contains(name)) {
      result.program.append(module.program);
    }
  }

  if (!hasExplicitFinish && result.program.runUntil == 0) {
    result.program.runUntil = 100;
  }
  return result;
}

} // namespace x4sv
