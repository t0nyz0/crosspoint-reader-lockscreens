#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>

namespace dashboard {

constexpr uint32_t nextPoll(uint32_t base, uint8_t failures) {
  if (failures < 2 || base >= 3600) return base;
  const auto shift = failures > 5 ? 4 : failures - 1;
  const uint32_t delay = base << shift;
  return delay > 3600 ? 3600 : delay;
}

constexpr uint32_t batteryInterval(uint32_t base, bool low) { return low && base < 7200 ? 7200 : base; }

// Returns -1 for invalid dates; otherwise Sunday = 0.
constexpr int weekday(std::string_view date) {
  if (date.size() != 10 || date[4] != '-' || date[7] != '-') return -1;
  for (size_t i : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u}) {
    if (date[i] < '0' || date[i] > '9') return -1;
  }
  int y = (date[0] - '0') * 1000 + (date[1] - '0') * 100 + (date[2] - '0') * 10 + date[3] - '0';
  const int m = (date[5] - '0') * 10 + date[6] - '0';
  const int d = (date[8] - '0') * 10 + date[9] - '0';
  if (y < 1900 || m < 1 || m > 12 || d < 1) return -1;
  constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
  if (d > days[m - 1] + (m == 2 && leap)) return -1;
  constexpr int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) --y;
  return (y + y / 4 - y / 100 + y / 400 + offsets[m - 1] + d) % 7;
}

}  // namespace dashboard
