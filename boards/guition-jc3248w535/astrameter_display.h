#pragma once

// Helpers for astrameter-display.yaml: number formatting, the LVGL styling the
// screen switches at runtime, the battery totals read off ct002, and the
// 15-minute trend drawn as two LVGL lines.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

#include "esphome.h"

namespace amd {

// Palette, as in preview.html.
constexpr uint32_t TEXT = 0xe8ecf1;
constexpr uint32_t MUTED = 0x8793a3;
constexpr uint32_t PANEL = 0x171d25;
constexpr uint32_t IMPORT = 0xffb347;
constexpr uint32_t EXPORT = 0x4cd98a;
constexpr uint32_t BALANCED = 0x5cc8e6;
constexpr uint32_t BATTERY = 0x7fa8ff;
constexpr uint32_t WARN = 0xff7a59;
constexpr uint32_t WARN_BG = 0x3a2420;

// Within this many watts of zero the grid counts as balanced: about the
// balancer's own settling band.
constexpr float BALANCED_W = 25.0f;
// Below this a battery counts as idle.
constexpr float IDLE_W = 10.0f;

inline lv_obj_t *obj(void *widget) { return static_cast<lv_obj_t *>(widget); }

inline void text(void *widget, const std::string &s) { lv_label_set_text(obj(widget), s.c_str()); }

inline void color(void *widget, uint32_t hex) {
  lv_obj_set_style_text_color(obj(widget), lv_color_hex(hex), LV_PART_MAIN);
}

inline void show(void *widget, bool visible) {
  if (visible) {
    lv_obj_remove_flag(obj(widget), LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(obj(widget), LV_OBJ_FLAG_HIDDEN);
  }
}

// A tile in its normal or its warning look.
inline void tile(void *widget, bool warn) {
  lv_obj_set_style_bg_color(obj(widget), lv_color_hex(warn ? WARN_BG : PANEL), LV_PART_MAIN);
  lv_obj_set_style_border_width(obj(widget), warn ? 1 : 0, LV_PART_MAIN);
  lv_obj_set_style_border_color(obj(widget), lv_color_hex(WARN), LV_PART_MAIN);
}

// "3 210 W": a space between thousands, as the built-in fonts are ASCII only.
inline std::string watts(float w) {
  if (std::isnan(w)) return "--- W";
  long v = std::lround(w);
  const bool negative = v < 0;
  const std::string digits = std::to_string(negative ? -v : v);
  std::string out = negative ? "-" : "";
  for (size_t i = 0; i < digits.size(); ++i) {
    out += digits[i];
    const size_t left = digits.size() - 1 - i;
    if (left > 0 && left % 3 == 0) out += ' ';
  }
  return out + " W";
}

inline std::string kwh(float value) {
  if (std::isnan(value)) return "--- kWh";
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%.1f kWh", value);
  return buf;
}

// What the batteries ct002 steers deliver right now: positive = discharging.
inline float battery_watts(esphome::ct002::CT002Component *ct) {
  float sum = 0.0f;
  for (const auto &id : ct->reporting_consumer_ids()) sum += ct->snapshot_consumer(id).reported_power;
  return sum;
}

// ── 15-minute trend: one sample every 10 s ────────────────────────────────
constexpr size_t TREND_POINTS = 90;
constexpr int PLOT_W = 296;
constexpr int PLOT_H = 150;

struct Trend {
  std::array<float, TREND_POINTS> grid{};
  std::array<float, TREND_POINTS> battery{};
  size_t count{0};

  void push(float g, float b) {
    if (std::isnan(g)) g = 0.0f;
    if (std::isnan(b)) b = 0.0f;
    if (count == TREND_POINTS) {
      std::rotate(grid.begin(), grid.begin() + 1, grid.end());
      std::rotate(battery.begin(), battery.begin() + 1, battery.end());
      --count;
    }
    grid[count] = g;
    battery[count] = b;
    ++count;
  }
};

inline Trend &trend() {
  static Trend t;
  return t;
}

inline void draw_series(esphome::lvgl::LvLineType *line, const std::array<float, TREND_POINTS> &values,
                        size_t count, float lo, float hi) {
  esphome::FixedVector<lv_point_precise_t> pts;
  pts.init(count < 2 ? 2 : count);
  if (count < 2) {
    // Nothing to draw yet: a zero-length line.
    pts.push_back(lv_point_precise_t{0, 0});
    pts.push_back(lv_point_precise_t{0, 0});
  } else {
    for (size_t i = 0; i < count; ++i) {
      const float x = static_cast<float>(i) * (PLOT_W - 1) / (TREND_POINTS - 1);
      const float y = (hi - values[i]) / (hi - lo) * (PLOT_H - 1);
      pts.push_back(lv_point_precise_t{static_cast<lv_value_precise_t>(x),
                                       static_cast<lv_value_precise_t>(y)});
    }
  }
  line->set_points(std::move(pts));
}

// Redraw both series and the zero line on one shared scale that always
// includes 0 W and spans at least 400 W.
inline void draw_trend(esphome::lvgl::LvLineType *grid_line, esphome::lvgl::LvLineType *battery_line,
                       esphome::lvgl::LvLineType *zero_line) {
  Trend &t = trend();
  float lo = 0.0f;
  float hi = 0.0f;
  for (size_t i = 0; i < t.count; ++i) {
    lo = std::min({lo, t.grid[i], t.battery[i]});
    hi = std::max({hi, t.grid[i], t.battery[i]});
  }
  const float span = hi - lo;
  if (span < 400.0f) {
    lo -= (400.0f - span) / 2.0f;
    hi += (400.0f - span) / 2.0f;
  }
  lo -= (hi - lo) * 0.05f;
  hi += (hi - lo) * 0.05f;
  draw_series(grid_line, t.grid, t.count, lo, hi);
  draw_series(battery_line, t.battery, t.count, lo, hi);
  const auto zero_y = static_cast<lv_value_precise_t>(hi / (hi - lo) * (PLOT_H - 1));
  esphome::FixedVector<lv_point_precise_t> zero;
  zero.init(2);
  zero.push_back(lv_point_precise_t{0, zero_y});
  zero.push_back(lv_point_precise_t{PLOT_W - 1, zero_y});
  zero_line->set_points(std::move(zero));
}

}  // namespace amd
