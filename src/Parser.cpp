#include "x4sv/Parser.hpp"

#include "x4sv/SvSubsetParser.hpp"

#include <fstream>
#include <sstream>

namespace x4sv {

namespace {

std::string trim(const std::string &text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    return "";
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

std::vector<std::string> tokenize(const std::string &line) {
  std::vector<std::string> tokens;
  std::string current;
  bool inQuote = false;

  for (std::size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (!inQuote && c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
      break;
    }
    if (c == '"') {
      inQuote = !inQuote;
      continue;
    }
    if (!inQuote && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
      if (!current.empty()) {
        tokens.push_back(current);
        current.clear();
      }
      continue;
    }
    current.push_back(c);
  }

  if (!current.empty()) {
    tokens.push_back(current);
  }
  return tokens;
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

ParseResult errorAt(const std::string &source, std::uint32_t line,
                    const std::string &message) {
  ParseResult result;
  result.error = source + ":" + std::to_string(line) + ": " + message;
  return result;
}

std::string joinTail(const std::vector<std::string> &tokens,
                     std::size_t start) {
  std::string result;
  for (std::size_t i = start; i < tokens.size(); ++i) {
    if (!result.empty()) {
      result.push_back(' ');
    }
    result += tokens[i];
  }
  return result;
}

bool parseUnaryOp(const std::string &text, UnaryOp &op) {
  if (text == "buf") {
    op = UnaryOp::Buf;
    return true;
  }
  if (text == "not") {
    op = UnaryOp::Not;
    return true;
  }
  return false;
}

bool parseBinaryOp(const std::string &text, BinaryOp &op) {
  if (text == "and") {
    op = BinaryOp::And;
    return true;
  }
  if (text == "or") {
    op = BinaryOp::Or;
    return true;
  }
  if (text == "xor") {
    op = BinaryOp::Xor;
    return true;
  }
  return false;
}

} // namespace

ParseResult Parser::parse(std::istream &input,
                          const std::string &sourceName) const {
  ParseResult result;
  std::string line;
  std::uint32_t lineNo = 0;
  bool hasRun = false;

  while (std::getline(input, line)) {
    ++lineNo;
    line = trim(line);
    if (line.empty() || line[0] == '#') {
      continue;
    }

    const auto tokens = tokenize(line);
    if (tokens.empty()) {
      continue;
    }

    if (tokens[0] == "signal") {
      if (tokens.size() != 3) {
        return errorAt(sourceName, lineNo, "usage: signal <name> <value>");
      }
      auto value = LogicVector::parse(tokens[2]);
      if (!value) {
        return errorAt(sourceName, lineNo, "invalid 4-state value `" +
                                             tokens[2] + "`");
      }
      result.program.declarations.push_back(
          Action{ActionKind::DeclareSignal, 0, Region::Active, tokens[1],
                 *value, "", 0, 0, lineNo});
      continue;
    }

    if (tokens[0] == "run") {
      if (tokens.size() != 2 || !parseTime(tokens[1], result.program.runUntil)) {
        return errorAt(sourceName, lineNo, "usage: run <time>");
      }
      hasRun = true;
      continue;
    }

    if (tokens[0] == "comb") {
      if (tokens.size() < 4 || tokens[2] != "=") {
        return errorAt(sourceName, lineNo,
                       "usage: comb <dst> = <src> | <op> <src> [rhs]");
      }

      if (tokens.size() == 4) {
        result.program.rtl.addUnary(tokens[1], UnaryOp::Buf, tokens[3], lineNo);
        continue;
      }

      UnaryOp unary = UnaryOp::Buf;
      if (tokens.size() == 5 && parseUnaryOp(tokens[3], unary)) {
        result.program.rtl.addUnary(tokens[1], unary, tokens[4], lineNo);
        continue;
      }

      BinaryOp binary = BinaryOp::And;
      if (tokens.size() == 6 && parseBinaryOp(tokens[3], binary)) {
        result.program.rtl.addBinary(tokens[1], binary, tokens[4], tokens[5],
                                     lineNo);
        continue;
      }

      if (tokens.size() == 7 && tokens[3] == "mux") {
        result.program.rtl.addMux(tokens[1], tokens[4], tokens[5], tokens[6],
                                  lineNo);
        continue;
      }

      return errorAt(sourceName, lineNo, "invalid comb expression");
    }

    if (tokens[0] == "dff") {
      if (tokens.size() != 7 || tokens[2] != "=" || tokens[4] != "on" ||
          tokens[5] != "posedge") {
        return errorAt(sourceName, lineNo,
                       "usage: dff <dst> = <src> on posedge <clock>");
      }
      result.program.rtl.addDff(tokens[1], tokens[3], tokens[6], lineNo);
      continue;
    }

    if (tokens[0] == "tick") {
      if (tokens.size() != 5) {
        return errorAt(sourceName, lineNo,
                       "usage: tick <signal> <start> <period> <count>");
      }
      Time start = 0;
      Time period = 0;
      Time count = 0;
      if (!parseTime(tokens[2], start) || !parseTime(tokens[3], period) ||
          !parseTime(tokens[4], count) || period < 2) {
        return errorAt(sourceName, lineNo,
                       "tick requires numeric start, period >= 2, and count");
      }
      result.program.scheduled.push_back(
          Action{ActionKind::Tick, start, Region::Active, tokens[1], {}, "",
                 period, count, lineNo});
      continue;
    }

    if (tokens[0] == "expect") {
      if (tokens.size() != 5) {
        return errorAt(sourceName, lineNo,
                       "usage: expect <time> <region> <signal> <value>");
      }
      Time time = 0;
      Region region = Region::Observed;
      auto value = LogicVector::parse(tokens[4]);
      if (!parseTime(tokens[1], time) || !parseRegion(tokens[2], region) ||
          !value) {
        return errorAt(sourceName, lineNo, "invalid expect statement");
      }
      result.program.scheduled.push_back(
          Action{ActionKind::Expect, time, region, tokens[3], *value, "", 0, 0,
                 lineNo});
      continue;
    }

    if (tokens[0] == "at") {
      if (tokens.size() < 4) {
        return errorAt(sourceName, lineNo,
                       "usage: at <time> <region> <set|display> ...");
      }
      Time time = 0;
      Region region = Region::Active;
      if (!parseTime(tokens[1], time) || !parseRegion(tokens[2], region)) {
        return errorAt(sourceName, lineNo, "invalid time or region");
      }

      if (tokens[3] == "set") {
        if (tokens.size() != 6) {
          return errorAt(sourceName, lineNo,
                         "usage: at <time> <region> set <name> <value>");
        }
        auto value = LogicVector::parse(tokens[5]);
        if (!value) {
          return errorAt(sourceName, lineNo, "invalid 4-state value `" +
                                               tokens[5] + "`");
        }
        result.program.scheduled.push_back(
            Action{ActionKind::SetSignal, time, region, tokens[4], *value, "",
                   0, 0, lineNo});
        continue;
      }

      if (tokens[3] == "display") {
        result.program.scheduled.push_back(
            Action{ActionKind::Display, time, region, "", {}, joinTail(tokens, 4),
                   0, 0, lineNo});
        continue;
      }

      return errorAt(sourceName, lineNo, "unknown timed action `" + tokens[3] +
                                           "`");
    }

    return errorAt(sourceName, lineNo, "unknown command `" + tokens[0] + "`");
  }

  if (!hasRun) {
    result.program.runUntil = 100;
  }

  return result;
}

ParseResult Parser::parseFile(const std::filesystem::path &path) const {
  std::ifstream input(path);
  if (!input) {
    ParseResult result;
    result.error = "could not open `" + path.string() + "`";
    return result;
  }
  const auto ext = path.extension().string();
  if (ext == ".sv" || ext == ".svh") {
    return SvSubsetParser{}.parse(input, path.string());
  }
  return parse(input, path.string());
}

ParseResult
Parser::parseFiles(const std::vector<std::filesystem::path> &paths) const {
  ParseResult result;
  if (paths.empty()) {
    result.error = "no input files";
    return result;
  }

  for (const auto &path : paths) {
    auto parsed = parseFile(path);
    if (!parsed.ok()) {
      return parsed;
    }
    result.program.append(parsed.program);
  }
  return result;
}

} // namespace x4sv
