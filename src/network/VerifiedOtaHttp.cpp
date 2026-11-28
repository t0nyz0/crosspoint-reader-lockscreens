#include "VerifiedOtaHttp.h"

#include <Logging.h>
#include <Memory.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <strings.h>
#include <time.h>

#include <cstring>

#include "OtaOrigin.h"
#include "WifiPowerSaveGuard.h"

namespace ota {
namespace {
esp_err_t captureLocation(esp_http_client_event_t* event) {
  if (event->event_id == HTTP_EVENT_ON_HEADER && event->header_key && event->header_value &&
      strcasecmp(event->header_key, "Location") == 0) {
    auto& location = *static_cast<std::string*>(event->user_data);
    size_t length = strnlen(event->header_value, 2049);
    if (length <= 2048 && location.empty()) location.assign(event->header_value, length);
  }
  return ESP_OK;
}
bool isRedirect(int status) {
  return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}
}  // namespace

bool fetchVerified(const std::string& initial, const std::function<bool(const uint8_t*, size_t)>& sink) {
  if (!allowedOrigin(initial)) return false;
  if (time(nullptr) < 1735689600 && !trustedtime::syncNow(5000)) {
    LOG_ERR("OTA", "Cannot verify certificates until the clock is set");
    return false;
  }
  WifiPowerSaveGuard guard;
  auto buffer = makeUniqueNoThrow<uint8_t[]>(2048);
  if (!buffer) return false;
  std::string current = initial;
  for (int hop = 0; hop <= 4; ++hop) {
    if (!allowedOrigin(current)) return false;
    std::string location;
    esp_http_client_config_t config{};
    config.url = current.c_str();
    config.user_agent = "CrossPoint-ESP32-" CROSSPOINT_VERSION;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.disable_auto_redirect = true;
    config.timeout_ms = 12000;
    config.buffer_size = 2048;
    config.event_handler = captureLocation;
    config.user_data = &location;
    const auto client = esp_http_client_init(&config);
    if (!client) return false;
    bool ok = false;
    int status = 0;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0) {
      status = esp_http_client_get_status_code(client);
      if (status == 200) {
        // A failed or truncated stream never changes the boot slot.
        bool accepted = true;
        size_t received = 0;
        while (!esp_http_client_is_complete_data_received(client)) {
          const int bytes = esp_http_client_read(client, reinterpret_cast<char*>(buffer.get()), 2048);
          if (bytes == 0 && esp_http_client_is_complete_data_received(client)) break;
          if (bytes <= 0 || !sink(buffer.get(), static_cast<size_t>(bytes))) {
            accepted = false;
            break;
          }
          received += bytes;
        }
        ok = accepted && received != 0 && esp_http_client_is_complete_data_received(client);
      }
      esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    if (!isRedirect(status)) return ok;
    std::string next;
    if (location.empty() || !freeink::SecureHttpClient::resolveUrl(current, location, next)) return false;
    current = std::move(next);
  }
  return false;
}
}  // namespace ota
