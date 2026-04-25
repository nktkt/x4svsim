#include "x4sv/VcdWriter.hpp"

#include "x4sv/Version.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <map>
#include <vector>

namespace x4sv {

namespace {

bool isInternalSignal(const std::string &name) {
  return name.find("__x4_const_") != std::string::npos;
}

std::vector<std::string> splitScopePath(const std::string &name) {
  std::vector<std::string> parts;
  std::string current;
  for (char c : name) {
    if (c == '$') {
      if (!current.empty()) {
        parts.push_back(current);
        current.clear();
      }
      continue;
    }
    current.push_back(c);
  }
  if (!current.empty()) {
    parts.push_back(current);
  }
  return parts;
}

void insertSignal(VcdNode &root, const std::string &name) {
  const auto parts = splitScopePath(name);
  if (parts.empty()) {
    root.signals.push_back(name);
    return;
  }

  VcdNode *node = &root;
  for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
    node = &node->children[parts[i]];
  }
  node->signals.push_back(name);
}

std::string leafName(const std::string &name) {
  const auto parts = splitScopePath(name);
  if (parts.empty()) {
    return name;
  }
  return parts.back();
}

} // namespace

bool VcdWriter::open(const std::filesystem::path &path, std::string &error) {
  output_.open(path);
  if (!output_) {
    error = "could not open VCD output `" + path.string() + "`";
    return false;
  }
  return true;
}

void VcdWriter::declare(
    const std::unordered_map<std::string, LogicVector> &signals) {
  if (!output_ || declared_) {
    return;
  }

  std::vector<std::string> names;
  names.reserve(signals.size());
  for (const auto &[name, _] : signals) {
    if (isInternalSignal(name)) {
      continue;
    }
    names.push_back(name);
  }
  std::sort(names.begin(), names.end());

  output_ << "$date\n  " << std::time(nullptr) << "\n$end\n";
  output_ << "$version\n  " << kProductName << " " << kVersion << "\n$end\n";
  output_ << "$timescale 1ns $end\n";
  output_ << "$scope module x4svsim $end\n";

  VcdNode root;
  for (std::size_t i = 0; i < names.size(); ++i) {
    const auto it = signals.find(names[i]);
    if (it == signals.end()) {
      continue;
    }
    const std::string id = makeId(i);
    ids_[names[i]] = id;
    insertSignal(root, names[i]);
  }

  emitDeclarations(root, signals);

  output_ << "$upscope $end\n";
  output_ << "$enddefinitions $end\n";
  declared_ = true;
}

void VcdWriter::emitDeclarations(
    const VcdNode &node,
    const std::unordered_map<std::string, LogicVector> &signals) {
  std::vector<std::string> nodeSignals = node.signals;
  std::sort(nodeSignals.begin(), nodeSignals.end());
  for (const std::string &name : nodeSignals) {
    const auto signalIt = signals.find(name);
    const auto idIt = ids_.find(name);
    if (signalIt == signals.end() || idIt == ids_.end()) {
      continue;
    }
    output_ << "$var wire " << signalIt->second.width() << " " << idIt->second
            << " " << sanitizeName(leafName(name)) << " $end\n";
  }

  for (const auto &[scope, child] : node.children) {
    output_ << "$scope module " << sanitizeName(scope) << " $end\n";
    emitDeclarations(child, signals);
    output_ << "$upscope $end\n";
  }
}

void VcdWriter::emit(Time time, const std::string &name,
                     const LogicVector &value) {
  if (!output_ || !declared_) {
    return;
  }
  const auto it = ids_.find(name);
  if (it == ids_.end()) {
    return;
  }
  if (time != lastTime_) {
    output_ << "#" << time << "\n";
    lastTime_ = time;
  }
  if (value.width() == 1) {
    output_ << value.toString() << it->second << "\n";
  } else {
    output_ << "b" << value.toString() << " " << it->second << "\n";
  }
}

std::string VcdWriter::makeId(std::size_t index) {
  std::string id;
  do {
    id.push_back(static_cast<char>('!' + (index % 94)));
    index /= 94;
  } while (index != 0);
  return id;
}

std::string VcdWriter::sanitizeName(const std::string &name) {
  std::string result = name;
  for (char &c : result) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$')) {
      c = '_';
    }
  }
  return result;
}

} // namespace x4sv
