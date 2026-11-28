#pragma once
#include <cstddef>
#include <cstdint>

class GfxRenderer;
struct ThemeMetrics;

// Shared TRMNL-style rendering helpers for the polling dashboards
// (GitHub / Weather / Tempest): a chunky dot-matrix "hero number" font, a
// compact-count formatter, and the common footer bar (brand icon + label +
// last-updated stamp + identity string + battery).
namespace DashboardUI {

// Draw text using 5x7 dot-matrix glyphs (0-9, '.', '-', 'k', 'F', '%').
// Unsupported characters advance the cursor but draw nothing.
void drawBigText(const GfxRenderer& renderer, int x, int y, const char* text, int dot);
int bigTextWidth(const char* text, int dot);

// "3640" -> "3.6k" for values >= 1000 (hero-number display); small values pass through.
void formatCompact(uint32_t n, char* out, size_t outLen);

// One stat tile in the TRMNL grid style: a dithered accent bar on the left,
// the value in the big dot-matrix font, and a small label beneath it. (x, y)
// is the top-left of the value text; the accent bar sits just left of it.
// Shared by every dashboard so landscape and portrait grids look identical.
void drawStatTile(const GfxRenderer& renderer, int x, int y, const char* value, const char* label);

// Function pointer to draw a small (~26px) footer brand mark at (x, y), top-left origin.
using BrandIconFn = void (*)(const GfxRenderer& renderer, int x, int y);

// Draws the shared footer: separator line, brand icon + label (bottom-left),
// "<updatedPrefix> <lastUpdated>" centered (skipped if lastUpdated is empty),
// and identity text + battery icon (bottom-right). Landscape coordinates.
void drawFooter(const GfxRenderer& renderer, const ThemeMetrics& metrics, int pageWidth, int pageHeight, int sideMargin,
                BrandIconFn drawIcon, const char* brandLabel, const char* updatedPrefix, const char* lastUpdated,
                const char* identity);

// Build the low-battery footer status line, e.g. "Battery low 14% ~9h" (or
// "~3d" for multi-day, or just "Battery low 14%" when no runtime prediction is
// available yet). Written into `buf` for use as the footer's updated-prefix slot
// when the dashboard is running low, so the warning reuses the existing footer
// text without extra layout. The label is localized.
void formatBatteryWarning(char* buf, size_t bufLen, uint8_t pct, bool predictionValid, float hoursRemaining);

// Sync the ESP32 internal clock via SNTP (only if not already set; the RTC
// domain stays powered through timed deep sleep). Unless a zone was chosen in
// Clock settings, re-detect the local UTC offset (DST included) from the
// connection's IP on an occasional poll when clockTzAutoDetect is on. Always finishes by re-applying
// the user's timezone to TZ (timezones::applyToClock). Requires WiFi.
void syncClockAndTimezone(bool allowIpLookup = true);

// Format the current local time (after syncClockAndTimezone) as
// "Jul 8 7:29 PM". Writes an empty string if the clock has never been synced,
// so callers can hide the "Updated" line rather than lie.
void formatUpdatedStamp(char* buf, size_t bufLen);

// Day of week (-1 = invalid, 0 = Sunday) for an ISO "YYYY-MM-DD" date, via Sakamoto's algorithm.
int dayOfWeekSunday0(const char* isoDate);
extern const char* const DAY_ABBREV[7];  // "Sun".."Sat", indexed by dayOfWeekSunday0()

// Broad weather condition, drawn as a simple primitive-based icon (no bitmap
// assets). Shared so any dashboard can show a "Clear"/"Rain"/etc. glyph,
// whether it derives the category from a provider's condition code (Weather)
// or a local heuristic (Tempest).
enum class WxCategory { Clear, PartlyCloudy, Cloudy, Fog, Drizzle, Rain, Snow, Storm };
void drawWeatherIcon(const GfxRenderer& renderer, WxCategory category, int x, int y, int size);

// Small circular dial with a needle pointing toward windDegrees (0 = North,
// clockwise), plus the compass label ("NW" etc.) printed under it.
void drawWindDial(const GfxRenderer& renderer, int cx, int cy, int radius, int windDegrees);
const char* compassDirection(int degrees);

}  // namespace DashboardUI
