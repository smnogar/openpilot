#pragma once

#include <cstdint>
#include <string>

class RateKeeper {
public:
  // max_catch_up_frames: after an overrun of up to this many frames, keep the original
  // schedule so the following loops catch up and the long-run rate stays exact. Later
  // than that (or 0, the default) the schedule restarts from now, as before.
  RateKeeper(const std::string &name, float rate, float print_delay_threshold = 0, int max_catch_up_frames = 0);
  ~RateKeeper() {}
  bool keepTime();
  bool monitorTime();
  inline uint64_t frame() const { return frame_; }
  inline double remaining() const { return remaining_; }

private:
  double interval;
  double next_frame_time;
  double last_monitor_time;
  double remaining_ = 0;
  float print_delay_threshold = 0;
  double max_catch_up = 0;
  uint64_t frame_ = 0;
  std::string name;
};
