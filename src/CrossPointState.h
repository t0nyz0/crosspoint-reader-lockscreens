#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <cstdint>
#include <string>

class CrossPointState : public PersistableStore<CrossPointState> {
  CrossPointState() = default;

  friend class PersistableStore<CrossPointState>;

 public:
  static constexpr uint8_t SLEEP_AVOID_REPEAT_LOOKBACK = 5;

  std::string openEpubPath;
  uint32_t sleepLcgCount = 0;
  uint32_t sleepLcgState = 0;
  uint32_t sleepOverlayLcgCount = 0;
  uint32_t sleepOverlayLcgState = 0;
  uint8_t readerActivityLoadCount = 0;
  bool lastSleepFromReader = false;
  bool showBootScreen = true;

  // Which timed-poll dashboard (if any) is armed for its hourly/periodic timed
  // deep sleep cycle. Boot uses this to route an RTC timer wake back into the
  // right dashboard activity; any other wake reason clears it back to NONE.
  enum ActiveDashboard : uint8_t {
    DASHBOARD_NONE = 0,
    DASHBOARD_GITHUB = 1,
    DASHBOARD_WEATHER = 2,
    DASHBOARD_TEMPEST = 3
  };
  uint8_t activeDashboardMode = DASHBOARD_NONE;

  // Reference point for the Tempest dashboard's ~3-hour pressure tendency
  // (classic "rising/falling/steady" reading). Refreshed only once the
  // reference gets old, so short polling intervals still measure a
  // meaningful window instead of a noisy few-minute delta.
  float tempestTrendRefPressureInHg = 0;
  uint32_t tempestTrendRefEpoch = 0;

  static const char* getFilePath() { return "/.crosspoint/state.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  void getSleepLCG(uint32_t& seed, uint32_t& state, uint16_t& indexesLeft, uint16_t& indexesTotal) const;
  void getSleepOverlayLCG(uint32_t& seed, uint32_t& state, uint16_t& indexesLeft, uint16_t& indexesTotal) const;

  void setSleepLCG(uint32_t seed, uint32_t state, uint16_t indexesLeft, uint16_t indexesTotal);
  void setSleepOverlayLCG(uint32_t seed, uint32_t state, uint16_t indexesLeft, uint16_t indexesTotal);
};

#define APP_STATE CrossPointState::getInstance()
