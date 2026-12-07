#include "WeatherDashboardActivity.h"

#include <ArduinoJson.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DashboardSleep.h"
#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "WifiCredentialStore.h"
#include "activities/dashboard/DashboardPower.h"
#include "activities/dashboard/DashboardResponse.h"
#include "activities/dashboard/DashboardUI.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
// WMO weather codes (https://open-meteo.com/en/docs) collapsed into the
// shared DashboardUI::WxCategory for a short label + primitive-drawn icon.
DashboardUI::WxCategory categoryForCode(int code) {
  if (code == 0) return DashboardUI::WxCategory::Clear;
  if (code == 1 || code == 2) return DashboardUI::WxCategory::PartlyCloudy;
  if (code == 3) return DashboardUI::WxCategory::Cloudy;
  if (code == 45 || code == 48) return DashboardUI::WxCategory::Fog;
  if (code >= 51 && code <= 57) return DashboardUI::WxCategory::Drizzle;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return DashboardUI::WxCategory::Rain;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return DashboardUI::WxCategory::Snow;
  if (code >= 95) return DashboardUI::WxCategory::Storm;
  return DashboardUI::WxCategory::Cloudy;
}

void drawWeatherBrandIcon(const GfxRenderer& renderer, int x, int y) {
  DashboardUI::drawWeatherIcon(renderer, DashboardUI::WxCategory::Clear, x, y, 22);
}
}  // namespace

void WeatherDashboardActivity::onEnter() {
  Activity::onEnter();

  if (SETTINGS.weatherZip[0] == '\0') {
    if (autoRefresh) {
      exitDashboardMode();
      finish();
      return;
    }
    promptZip();
    return;
  }

  beginUpdate();
}

void WeatherDashboardActivity::onExit() {
  Activity::onExit();
  if (wifiUsed && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

void WeatherDashboardActivity::promptZip() {
  startActivityForResult(
      std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_WEATHER_ZIP), SETTINGS.weatherZip,
                                              sizeof(SETTINGS.weatherZip) - 1, InputType::Text),
      [this](const ActivityResult& result) {
        if (result.isCancelled) {
          if (SETTINGS.weatherZip[0] == '\0') {
            finish();
          } else {
            if (state == State::Showing) sleepAt = millis() + DISPLAY_GRACE_INTERACTIVE_MS;
            requestUpdate();
          }
          return;
        }
        const auto& kb = std::get<KeyboardResult>(result.data);
        strncpy(SETTINGS.weatherZip, kb.text.c_str(), sizeof(SETTINGS.weatherZip) - 1);
        SETTINGS.weatherZip[sizeof(SETTINGS.weatherZip) - 1] = '\0';
        SETTINGS.saveToFile();
        if (SETTINGS.weatherZip[0] == '\0') {
          finish();
          return;
        }
        beginUpdate();
      });
}

void WeatherDashboardActivity::beginUpdate() {
  state = State::Connecting;
  errorMessage = nullptr;
  sleepAt = 0;

  // Interactive hand-off: paint a connecting frame now so the WiFi connect +
  // fetch isn't a silent freeze on the previous screen (see showConnectingFrame).
  if (showConnectingFrame) requestUpdate();

  if (autoRefresh) {
    // Assess the battery un-loaded, before WiFi. Pause into a persistent
    // "charge me" frame if too low to keep polling safely.
    battery_ = DashboardPower::assess(SETTINGS.weatherRefreshMinutes * 60u);
    if (battery_.level == DashboardPower::Level::Critical) {
      state = State::Failed;
      errorMessage = tr(STR_DASHBOARD_BATTERY_PAUSED);
      requestUpdateAndWait();
      enterDashboardPowerOff();  // does not return
    }
  }

  if (WiFi.status() == WL_CONNECTED) {
    state = State::Fetching;
    if (!autoRefresh) requestUpdate();
    return;
  }

  wifiUsed = true;
  if (autoRefresh) {
    startDirectWifiConnect();
    return;
  }

  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled || WiFi.status() != WL_CONNECTED) {
                             finish();
                             return;
                           }
                           state = State::Fetching;
                           requestUpdate();
                         });
}

void WeatherDashboardActivity::startDirectWifiConnect() {
  {
    RenderLock lock(*this);
    WIFI_STORE.loadFromFile();
  }

  const std::string lastSsid = WIFI_STORE.getLastConnectedSsid();
  const std::optional<WifiCredential> cred = lastSsid.empty() ? std::nullopt : WIFI_STORE.findCredential(lastSsid);
  if (!cred) {
    LOG_ERR("WX", "No saved WiFi network for unattended refresh");
    state = State::Failed;
    errorMessage = tr(STR_DASHBOARD_WIFI_FAILED);
    return;
  }

  LOG_INF("WX", "Unattended refresh: connecting to %s", cred->ssid.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.begin(cred->ssid.c_str(), cred->password.empty() ? nullptr : cred->password.c_str());
  wifiConnectStart = millis();
}

void WeatherDashboardActivity::loop() {
  switch (state) {
    case State::Connecting:
      if (!autoRefresh) return;
      if (WiFi.status() == WL_CONNECTED) {
        state = State::Fetching;
        return;
      }
      if (millis() - wifiConnectStart >= WIFI_TIMEOUT_MS) {
        LOG_ERR("WX", "Unattended WiFi connect timed out");
        state = State::Failed;
        errorMessage = tr(STR_DASHBOARD_WIFI_FAILED);
        if (showConnectingFrame || !hasRetainedDashboard(CrossPointState::DASHBOARD_WEATHER)) requestUpdateAndWait();
        goToSleepAndPoll();
      }
      delay(25);  // yield while waiting for the radio to join
      return;

    case State::Fetching:
      if (!autoRefresh) {
        requestUpdateAndWait();
      }
      runFetch();
      return;

    case State::Showing:
    case State::Failed:
      break;
  }

  if (autoRefresh) {
    if (state == State::Showing || showConnectingFrame || !hasRetainedDashboard(CrossPointState::DASHBOARD_WEATHER))
      requestUpdateAndWait();
    goToSleepAndPoll();
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    exitDashboardMode();
    finish();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    sleepAt = 0;
    promptZip();
    return;
  }
  if (state == State::Showing && sleepAt != 0 && millis() >= sleepAt) {
    goToSleepAndPoll();
  }
}

bool WeatherDashboardActivity::geocodeIfNeeded() {
  if (strcmp(SETTINGS.weatherZip, SETTINGS.weatherGeocodedZip) == 0 && SETTINGS.weatherLat[0] != '\0') {
    return true;  // cache hit
  }

  char url[80];
  snprintf(url, sizeof(url), "http://api.zippopotam.us/us/%s", SETTINGS.weatherZip);
  auto body = dashboard::fetchJson(url, 4096);
  if (!body) {
    LOG_ERR("WX", "Geocode fetch failed for zip %s", SETTINGS.weatherZip);
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body.get()) != DeserializationError::Ok) return false;
  JsonArrayConst places = doc["places"];
  if (places.isNull() || places.size() == 0) return false;

  const char* lat = places[0]["latitude"] | "";
  const char* lon = places[0]["longitude"] | "";
  const char* place = places[0]["place name"] | "";
  const char* stateAbbrev = places[0]["state abbreviation"] | "";
  if (lat[0] == '\0' || lon[0] == '\0') return false;

  strncpy(SETTINGS.weatherLat, lat, sizeof(SETTINGS.weatherLat) - 1);
  SETTINGS.weatherLat[sizeof(SETTINGS.weatherLat) - 1] = '\0';
  strncpy(SETTINGS.weatherLon, lon, sizeof(SETTINGS.weatherLon) - 1);
  SETTINGS.weatherLon[sizeof(SETTINGS.weatherLon) - 1] = '\0';
  snprintf(SETTINGS.weatherPlaceName, sizeof(SETTINGS.weatherPlaceName), "%s, %s", place, stateAbbrev);
  strncpy(SETTINGS.weatherGeocodedZip, SETTINGS.weatherZip, sizeof(SETTINGS.weatherGeocodedZip) - 1);
  SETTINGS.weatherGeocodedZip[sizeof(SETTINGS.weatherGeocodedZip) - 1] = '\0';
  SETTINGS.saveToFile();
  LOG_INF("WX", "Geocoded %s -> %s,%s (%s)", SETTINGS.weatherZip, lat, lon, SETTINGS.weatherPlaceName);
  return true;
}

bool WeatherDashboardActivity::fetchWeather() {
  char url[300];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,"
           "apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,is_day&daily=weather_code,"
           "temperature_2m_max,temperature_2m_min,precipitation_probability_max&temperature_unit=fahrenheit&wind_"
           "speed_unit=mph&timezone=auto&forecast_days=%d",
           SETTINGS.weatherLat, SETTINGS.weatherLon, MAX_FORECAST_DAYS);

  auto body = dashboard::fetchJson(url, 4096);
  if (!body) {
    LOG_ERR("WX", "Weather fetch failed");
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body.get()) != DeserializationError::Ok) {
    LOG_ERR("WX", "Weather JSON parse failed");
    return false;
  }

  JsonObjectConst current = doc["current"];
  if (current.isNull()) return false;
  currentTempF = static_cast<int>(std::lround(current["temperature_2m"] | 0.0));
  feelsLikeF = static_cast<int>(std::lround(current["apparent_temperature"] | 0.0));
  humidityPct = current["relative_humidity_2m"] | 0;
  windMph = static_cast<int>(std::lround(current["wind_speed_10m"] | 0.0));
  currentWeatherCode = current["weather_code"] | 0;
  isDay = (current["is_day"] | 1) != 0;

  forecastCount = 0;
  rainChancePct = 0;
  JsonObjectConst daily = doc["daily"];
  if (!daily.isNull()) {
    JsonArrayConst times = daily["time"];
    JsonArrayConst codes = daily["weather_code"];
    JsonArrayConst highs = daily["temperature_2m_max"];
    JsonArrayConst lows = daily["temperature_2m_min"];
    JsonArrayConst rainProb = daily["precipitation_probability_max"];
    if (rainProb.size() > 0) rainChancePct = rainProb[0] | 0;

    const int n =
        std::min({(int)times.size(), (int)codes.size(), (int)highs.size(), (int)lows.size(), MAX_FORECAST_DAYS});
    for (int i = 0; i < n; i++) {
      const char* iso = times[i] | "";
      if (iso[0] == '\0') continue;
      const int dow = DashboardUI::dayOfWeekSunday0(iso);
      if (dow < 0) continue;
      strncpy(forecast[forecastCount].label, DashboardUI::DAY_ABBREV[dow], 3);
      forecast[forecastCount].label[3] = '\0';
      forecast[forecastCount].hi = static_cast<int>(std::lround(highs[i] | 0.0));
      forecast[forecastCount].lo = static_cast<int>(std::lround(lows[i] | 0.0));
      forecast[forecastCount].weatherCode = codes[i] | 0;
      forecastCount++;
    }
  }
  return true;
}

void WeatherDashboardActivity::runFetch() {
  DashboardUI::syncClockAndTimezone();

  if (!geocodeIfNeeded()) {
    LOG_ERR("WX", "Geocode failed");
    state = State::Failed;
    errorMessage = tr(STR_WEATHER_GEOCODE_FAILED);
  } else if (!fetchWeather()) {
    state = State::Failed;
    errorMessage = tr(STR_WEATHER_FETCH_FAILED);
  } else {
    DashboardUI::formatUpdatedStamp(lastUpdated, sizeof(lastUpdated));
    LOG_INF("WX", "%dF (feels %dF), humidity %d%%, wind %dmph, %d-day forecast", currentTempF, feelsLikeF, humidityPct,
            windMph, forecastCount);
    state = State::Showing;
  }

  if (!autoRefresh || state == State::Showing || showConnectingFrame ||
      !hasRetainedDashboard(CrossPointState::DASHBOARD_WEATHER)) {
    requestUpdateAndWait();
  }

  if (autoRefresh) {
    goToSleepAndPoll();
  } else if (state == State::Showing) {
    sleepAt = millis() + DISPLAY_GRACE_INTERACTIVE_MS;
  }
}

void WeatherDashboardActivity::goToSleepAndPoll() {
  uint32_t intervalS = SETTINGS.weatherRefreshMinutes * 60u;
  intervalS = DashboardPower::adjustIntervalSeconds(intervalS, battery_);  // stretch when low
  LOG_INF("WX", "Dashboard armed, sleeping for %u s", (unsigned)intervalS);
  enterDashboardSleep(CrossPointState::DASHBOARD_WEATHER, intervalS, state == State::Showing);
}

void WeatherDashboardActivity::exitDashboardMode() {
  if (APP_STATE.activeDashboardMode == CrossPointState::DASHBOARD_WEATHER) {
    APP_STATE.activeDashboardMode = CrossPointState::DASHBOARD_NONE;
    APP_STATE.saveToFile();
  }
}

void WeatherDashboardActivity::render(RenderLock&&) {
  switch (state) {
    case State::Connecting:
    case State::Fetching:
      renderMessage(tr(STR_WEATHER_UPDATING));
      break;
    case State::Failed:
      renderMessage(errorMessage ? errorMessage : tr(STR_WEATHER_FETCH_FAILED));
      break;
    case State::Showing:
      renderDashboard();
      break;
  }
}

void WeatherDashboardActivity::renderMessage(const char* message) const {
  const auto pageHeight = renderer.getScreenHeight();
  renderer.clearScreen();

  renderer.drawCenteredText(UI_12_FONT_ID, pageHeight / 2 - 30, tr(STR_WEATHER_DASHBOARD), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 5, message);

  if (!autoRefresh && state == State::Failed) {
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_WEATHER_CHANGE_ZIP), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}

void WeatherDashboardActivity::renderDashboard() const {
  const auto& metrics = UITheme::getInstance().getMetrics();

  const bool portrait = SETTINGS.lockScreenOrientation == CrossPointSettings::LOCK_ORIENT_PORTRAIT;
  const auto origOrientation = renderer.getOrientation();
  renderer.setOrientation(portrait ? GfxRenderer::Orientation::Portrait
                                   : GfxRenderer::Orientation::LandscapeCounterClockwise);
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const int sideMargin = portrait ? 30 : 40;

  renderer.clearScreen();

  // --- Stat data (shared) ---
  struct StatEntry {
    char value[16];
    const char* label;
  };
  StatEntry stats[4];
  snprintf(stats[0].value, sizeof(stats[0].value), "%dF", feelsLikeF);
  stats[0].label = tr(STR_WEATHER_FEELS_LIKE);
  snprintf(stats[1].value, sizeof(stats[1].value), "%d%%", humidityPct);
  stats[1].label = tr(STR_WEATHER_HUMIDITY);
  snprintf(stats[2].value, sizeof(stats[2].value), "%d", windMph);
  stats[2].label = tr(STR_WEATHER_WIND);
  snprintf(stats[3].value, sizeof(stats[3].value), "%d%%", rainChancePct);
  stats[3].label = tr(STR_WEATHER_RAIN_CHANCE);

  char hero[8];
  snprintf(hero, sizeof(hero), "%dF", currentTempF);

  if (portrait) {
    // Hero + condition icon on top, 2x2 grid, divider, vertical forecast list.
    renderer.fillRectDither(sideMargin - 16, 42, 8, 74, Color::DarkGray);
    DashboardUI::drawBigText(renderer, sideMargin, 42, hero, 10);
    renderer.drawText(UI_10_FONT_ID, sideMargin, 130, SETTINGS.weatherPlaceName);
    DashboardUI::drawWeatherIcon(renderer, categoryForCode(currentWeatherCode), pageWidth - sideMargin - 66, 50, 56);

    renderer.fillRect(sideMargin, 176, pageWidth - 2 * sideMargin, 1);

    for (int s = 0; s < 4; s++) {
      const int colX = sideMargin + 16 + (s % 2) * ((pageWidth - 2 * sideMargin) / 2 + 8);
      const int rowY = 200 + (s / 2) * 92;
      DashboardUI::drawStatTile(renderer, colX, rowY, stats[s].value, stats[s].label);
    }

    renderer.fillRect(sideMargin, 392, pageWidth - 2 * sideMargin, 1);

    // Forecast as a vertical list (reads better than a cramped row in portrait):
    // day (left, bold) | icon (mid) | hi/lo (right).
    if (forecastCount > 0) {
      const int rowH = 62;
      const int startY = 412;
      for (int i = 0; i < forecastCount; i++) {
        const int rowY = startY + i * rowH;
        renderer.drawText(UI_12_FONT_ID, sideMargin, rowY + 6, forecast[i].label, true, EpdFontFamily::BOLD);
        DashboardUI::drawWeatherIcon(renderer, categoryForCode(forecast[i].weatherCode), sideMargin + 150, rowY, 28);
        char line[16];
        snprintf(line, sizeof(line), "%d / %d", forecast[i].hi, forecast[i].lo);
        const int lineW = renderer.getTextWidth(UI_12_FONT_ID, line);
        renderer.drawText(UI_12_FONT_ID, pageWidth - sideMargin - lineW, rowY + 6, line);
      }
    }
  } else {
    // Hero + condition icon top-left, 2x2 grid top-right, horizontal forecast row.
    renderer.fillRectDither(sideMargin - 16, 42, 8, 74, Color::DarkGray);
    DashboardUI::drawBigText(renderer, sideMargin, 42, hero, 10);
    renderer.drawText(UI_10_FONT_ID, sideMargin, 130, SETTINGS.weatherPlaceName);
    DashboardUI::drawWeatherIcon(renderer, categoryForCode(currentWeatherCode), sideMargin + 220, 55, 40);

    for (int s = 0; s < 4; s++) {
      const int colX = 430 + (s % 2) * 190;
      const int rowY = 42 + (s / 2) * 78;
      DashboardUI::drawStatTile(renderer, colX, rowY, stats[s].value, stats[s].label);
    }

    constexpr int FORECAST_DIVIDER_Y = 196;
    const int forecastWidth = pageWidth - 2 * sideMargin;
    renderer.fillRect(sideMargin, FORECAST_DIVIDER_Y, forecastWidth, 1);

    if (forecastCount > 0) {
#ifdef OMIT_FONTS
      constexpr int HIGH_FONT = NOTOSANS_14_FONT_ID;
#else
      constexpr int HIGH_FONT = NOTOSANS_18_FONT_ID;
#endif
      constexpr int DAY_FONT = UI_12_FONT_ID;
      constexpr int LOW_FONT = UI_12_FONT_ID;
      constexpr int ICON_SIZE = 40;
      // Sun rays extend outside the icon's nominal square.
      const int iconOffset = renderer.getLineHeight(DAY_FONT) + 14;
      const int highOffset = iconOffset + ICON_SIZE + 15;
      const int lowOffset = highOffset + renderer.getLineHeight(HIGH_FONT) + 1;
      const int contentHeight = lowOffset + renderer.getLineHeight(LOW_FONT);
      const int forecastTop = FORECAST_DIVIDER_Y + 1;
      const int forecastHeight = pageHeight - 54 - forecastTop;  // leave the landscape footer untouched
      const int dayY = forecastTop + std::max(0, (forecastHeight - contentHeight) / 2);

      for (int i = 0; i < forecastCount; i++) {
        const auto& day = forecast[i];
        const int cx = sideMargin + (2 * i + 1) * forecastWidth / (2 * forecastCount);
        const auto drawInColumn = [&](int font, int y, const char* text, EpdFontFamily::Style style) {
          const int width = renderer.getTextWidth(font, text, style, BidiUtils::BidiBaseDir::LTR);
          renderer.drawText(font, cx - width / 2, y, text, true, style, BidiUtils::BidiBaseDir::LTR);
        };

        drawInColumn(DAY_FONT, dayY, day.label, EpdFontFamily::BOLD);
        DashboardUI::drawWeatherIcon(renderer, categoryForCode(day.weatherCode), cx - ICON_SIZE / 2, dayY + iconOffset,
                                     ICON_SIZE);
        char degrees[16];
        snprintf(degrees, sizeof(degrees), "%d°", day.hi);
        drawInColumn(HIGH_FONT, dayY + highOffset, degrees, EpdFontFamily::BOLD);
        snprintf(degrees, sizeof(degrees), "%d°", day.lo);
        drawInColumn(LOW_FONT, dayY + lowOffset, degrees, EpdFontFamily::REGULAR);
      }
    }
  }

  // --- Footer bar (updated time, or a low-battery warning in its place) ---
  const char* updPrefix = "";
  const char* updValue = "";
  char battWarn[48];
  if (autoRefresh && battery_.level == DashboardPower::Level::Low) {
    DashboardUI::formatBatteryWarning(battWarn, sizeof(battWarn), battery_.pct, battery_.predictionValid,
                                      battery_.hoursRemaining);
    updPrefix = battWarn;  // shown alone (empty value) via composeFooterStatus
  } else if (lastUpdated[0] != '\0') {
    updPrefix = tr(STR_DASHBOARD_UPDATED);
    updValue = lastUpdated;
  }
  DashboardUI::drawFooter(renderer, metrics, pageWidth, pageHeight, sideMargin, drawWeatherBrandIcon,
                          tr(STR_WEATHER_DASHBOARD), updPrefix, updValue, SETTINGS.weatherPlaceName);

  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
  renderer.setOrientation(origOrientation);
}
