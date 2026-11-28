#pragma once

#include <string_view>

namespace ota {
constexpr bool allowedOrigin(std::string_view url) {
  constexpr std::string_view scheme = "https://";
  if (url.substr(0, scheme.size()) != scheme) return false;
  url.remove_prefix(scheme.size());
  const auto slash = url.find('/');
  if (slash == url.npos) return false;
  const auto host = url.substr(0, slash);
  return host == "api.github.com" || host == "github.com" || host == "release-assets.githubusercontent.com" ||
         host == "objects.githubusercontent.com";
}
}  // namespace ota
