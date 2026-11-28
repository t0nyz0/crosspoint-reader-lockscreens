#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace ota {
bool fetchVerified(const std::string& url, const std::function<bool(const uint8_t*, size_t)>& sink);
}
