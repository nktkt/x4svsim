#include "x4sv/Scheduler.hpp"

#include "x4sv/Simulator.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace x4sv {

const char *toString(Region region) {
  switch (region) {
  case Region::Preponed:
    return "preponed";
  case Region::Active:
    return "active";
  case Region::Inactive:
    return "inactive";
  case Region::NBA:
    return "nba";
  case Region::Observed:
    return "observed";
  case Region::Reactive:
    return "reactive";
  case Region::Postponed:
    return "postponed";
  }
  return "active";
}

bool parseRegion(const std::string &text, Region &region) {
  std::string lowered;
  lowered.reserve(text.size());
  for (char c : text) {
    lowered.push_back(
        static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }

  static constexpr std::array<std::pair<const char *, Region>, 7> regions = {{
      {"preponed", Region::Preponed},
      {"active", Region::Active},
      {"inactive", Region::Inactive},
      {"nba", Region::NBA},
      {"observed", Region::Observed},
      {"reactive", Region::Reactive},
      {"postponed", Region::Postponed},
  }};

  const auto it =
      std::find_if(regions.begin(), regions.end(), [&](const auto &entry) {
        return lowered == entry.first;
      });
  if (it == regions.end()) {
    return false;
  }
  region = it->second;
  return true;
}

bool Scheduler::EventOrder::operator()(const Event &lhs,
                                       const Event &rhs) const {
  if (lhs.time != rhs.time) {
    return lhs.time > rhs.time;
  }
  if (lhs.region != rhs.region) {
    return static_cast<unsigned>(lhs.region) > static_cast<unsigned>(rhs.region);
  }
  return lhs.sequence > rhs.sequence;
}

void Scheduler::schedule(Time time, Region region, Callback callback) {
  events_.push(Event{time, region, nextSequence_++, std::move(callback)});
}

void Scheduler::run(SimContext &context, Time until) {
  while (!events_.empty()) {
    Event event = events_.top();
    if (event.time > until) {
      break;
    }
    events_.pop();
    context.now = event.time;
    context.region = event.region;
    event.callback(context);
  }
}

} // namespace x4sv
