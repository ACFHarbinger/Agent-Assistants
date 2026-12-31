// Qt-free ctest for the daily sketch core (#655).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/daily_sketch/daily_sketch_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::daily_sketch;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  const std::string empty = R"({
    "notice": "One timed prompt per day.",
    "today": "2026-12-30",
    "timer_seconds": 600,
    "generated": false,
    "filled_by_agent": false,
    "day": {"date": "2026-12-30", "prompt": "a cup on a wooden table",
            "timer_seconds": 600, "saved": false},
    "gallery": []
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(empty, root), "parse empty");
  Store store;
  expect(parse_store(root, store), "parse empty store");
  expect(store.day.prompt == "a cup on a wooden table", "prompt shown");
  expect(!store.day.saved, "empty day stays empty");
  expect(store.gallery.empty(), "empty gallery stays empty");
  expect(!store.generated && !store.filled_by_agent, "agents did not fill");
  expect(format_timer(600) == "10:00", "timer format");
  expect(image_path("2026-12-29") == "/daily-sketch/image?date=2026-12-29", "image path");

  const std::string saved = R"({
    "notice": "saved",
    "today": "2026-12-30",
    "timer_seconds": 600,
    "generated": false,
    "filled_by_agent": false,
    "day": {"date": "2026-12-30", "prompt": "a cup on a wooden table",
            "timer_seconds": 600, "saved": true, "saved_at": "2026-12-30T12:00:00Z",
            "drawn_by": "cross"},
    "gallery": [{"date": "2026-12-29", "prompt": "a hand holding a pencil",
                 "saved_at": "2026-12-29T12:00:00Z", "drawn_by": "cross", "bytes": 80}]
  })";
  expect(rp::dashboard::json_lite::parse(saved, root), "parse saved");
  expect(parse_store(root, store), "parse saved store");
  expect(store.day.saved && store.gallery.size() == 1, "gallery lists saved drawing");
  expect(store.gallery[0].drawn_by == "cross", "gallery is Cross's save");

  const std::string filled = R"({
    "day": {"date": "2026-12-30", "prompt": "x", "saved": false},
    "gallery": [{"date": "2026-12-30", "prompt": "x", "drawn_by": "agent", "bytes": 1}]
  })";
  expect(rp::dashboard::json_lite::parse(filled, root), "parse filled");
  expect(!parse_store(root, store), "reject agent-filled gallery");
  expect(!parse_store(Value::array(), store), "reject non-object");
  std::cout << "daily_sketch_core_test OK\n";
  return 0;
}
