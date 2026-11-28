#include <gtest/gtest.h>

#include "activities/dashboard/DashboardPolicy.h"
#include "network/OtaOrigin.h"

TEST(DashboardPolicy, ValidatesCalendarInputBeforeIndexing) {
  EXPECT_EQ(dashboard::weekday("2026-11-28"), 6);
  EXPECT_EQ(dashboard::weekday("2024-02-29"), 4);
  for (const auto bad : {"", "2", "2026-00-01", "2026-13-01", "2026-02-29", "2026-11-31", "2026-11-00", "0000-01-01",
                         "2026/11/28", "2026-xx-28", "2026-11-2a"}) {
    EXPECT_EQ(dashboard::weekday(bad), -1) << bad;
  }
}
TEST(DashboardPolicy, BackoffResetsAndNeverShortensConfiguredCadence) {
  EXPECT_EQ(dashboard::nextPoll(600, 0), 600);
  EXPECT_EQ(dashboard::nextPoll(600, 1), 600);
  EXPECT_EQ(dashboard::nextPoll(600, 2), 1200);
  EXPECT_EQ(dashboard::nextPoll(600, 255), 3600);
  EXPECT_EQ(dashboard::nextPoll(14400, 5), 14400);
}
TEST(DashboardPolicy, ExtendsOnlyLowPowerCadence) {
  EXPECT_EQ(dashboard::batteryInterval(600, false), 600);
  EXPECT_EQ(dashboard::batteryInterval(600, true), 7200);
  EXPECT_EQ(dashboard::batteryInterval(14400, true), 14400);
}
TEST(VerifiedOtaOrigin, AllowsGitHubOnlyOverHttps) {
  EXPECT_TRUE(ota::allowedOrigin("https://api.github.com/repos/user/repo/releases/latest"));
  EXPECT_TRUE(ota::allowedOrigin("https://github.com/user/repo/releases/download/v1/firmware.bin"));
  EXPECT_TRUE(ota::allowedOrigin("https://release-assets.githubusercontent.com/assets/object?signature=x"));
  EXPECT_TRUE(ota::allowedOrigin("https://objects.githubusercontent.com/assets/object"));
  for (const auto bad :
       {"http://github.com/file", "https://github.com@host.test/file", "https://github.com.host.test/file",
        "https://host.test/github.com/file", "https://github.com:1234/file", "https://api.github.com",
        "//github.com/file", "https://github.com?ignored/file", "https://github.com\\@other.test/file"}) {
    EXPECT_FALSE(ota::allowedOrigin(bad)) << bad;
  }
}
