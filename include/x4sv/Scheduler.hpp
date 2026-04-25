#pragma once

#include <cstdint>
#include <functional>
#include <queue>
#include <string>
#include <vector>

namespace x4sv {

using Time = std::uint64_t;

enum class Region : std::uint8_t {
  Preponed = 0,
  Active,
  Inactive,
  NBA,
  Observed,
  Reactive,
  Postponed
};

[[nodiscard]] const char *toString(Region region);
[[nodiscard]] bool parseRegion(const std::string &text, Region &region);

class SimContext;

class Scheduler {
public:
  using Callback = std::function<void(SimContext &)>;

  void schedule(Time time, Region region, Callback callback);
  void run(SimContext &context, Time until);
  [[nodiscard]] bool empty() const { return events_.empty(); }

private:
  struct Event {
    Time time = 0;
    Region region = Region::Active;
    std::uint64_t sequence = 0;
    Callback callback;
  };

  struct EventOrder {
    bool operator()(const Event &lhs, const Event &rhs) const;
  };

  std::priority_queue<Event, std::vector<Event>, EventOrder> events_;
  std::uint64_t nextSequence_ = 0;
};

} // namespace x4sv
