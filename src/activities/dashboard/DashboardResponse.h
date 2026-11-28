#pragma once

#include <Memory.h>

#include <cstring>
#include <string_view>

#include "network/HttpDownloader.h"

namespace dashboard {

// The callers expect small JSON documents. Reserve a fixed buffer so an
// oversized or malformed response cannot grow the C3 heap during TLS.
inline std::unique_ptr<char[]> fetchJson(const char* url, const size_t capacity, uint32_t budgetMs = 12000) {
  auto body = makeUniqueNoThrow<char[]>(capacity);
  if (!body || capacity == 0) return nullptr;
  size_t used = 0;
  HttpDownloader::FetchOptions options;
  options.budgetMs = budgetMs;
  const bool ok = HttpDownloader::fetchUrl(
      url,
      [&](const uint8_t* data, size_t len) {
        if (len > capacity - 1 - used) return false;
        memcpy(body.get() + used, data, len);
        used += len;
        return true;
      },
      options);
  if (!ok) return nullptr;
  body[used] = 0;
  return body;
}

}  // namespace dashboard
