"""Build compatibility for GitHub's contribution HTML response headers."""

import hashlib
from pathlib import Path

SDK_HEADER = Path("freeink-sdk/libs/network/SecureNet/include/SecureHttpClient.h")
UPSTREAM_SHA256 = "2b2cebe54a540722965d898f4fabfbd3812f6efd53042f6428e2ff4a4cb23769"
CHANGES = (
    (b"while (readLine(*_conn, line, headerDeadline, shouldAbort)) {",
     b"while (readLine(*_conn, line, headerDeadline, shouldAbort, MAX_RESPONSE_HEADER_LINE)) {"),
    (b"bool readLine(Client& c, std::string& line, unsigned long deadline, const AbortCallback& shouldAbort = nullptr) {",
     b"bool readLine(Client& c, std::string& line, unsigned long deadline, const AbortCallback& shouldAbort = nullptr,\n"
     b"                size_t maxLine = MAX_LINE) {"),
    (b"if (line.size() >= MAX_LINE) return false;", b"if (line.size() >= maxLine) return false;"),
    (b"static constexpr size_t MAX_LINE = 4096;  // header / chunk-size line cap",
     b"static constexpr size_t MAX_LINE = 4096;  // status and chunk-size line cap\n"
     b"  // GitHub's HTML response sends a CSP line over 4 KiB. The separate\n"
     b"  // 8 KiB cumulative limit still applies to all response headers.\n"
     b"  static constexpr size_t MAX_RESPONSE_HEADER_LINE = 6144;"),
)


def patch_bytes(raw):
    """Only accept the reviewed SDK bytes, or our own reversible output."""
    if hashlib.sha256(raw).hexdigest() != UPSTREAM_SHA256:
        original = raw
        for old, new in reversed(CHANGES):
            if original.count(new) != 1:
                raise RuntimeError("FreeInk SecureHttpClient changed; review the compatibility patch")
            original = original.replace(new, old, 1)
        if hashlib.sha256(original).hexdigest() != UPSTREAM_SHA256:
            raise RuntimeError("Unrecognized patched FreeInk SecureHttpClient")
        return raw
    for old, new in CHANGES:
        if raw.count(old) != 1:
            raise RuntimeError("FreeInk SecureHttpClient patch context did not match")
        raw = raw.replace(old, new, 1)
    return raw


if "Import" in globals():
    Import("env")
    header = Path(env.subst("$PROJECT_DIR")) / SDK_HEADER
    old = header.read_bytes()
    new = patch_bytes(old)
    if new != old:
        header.write_bytes(new)
        print("Applied FreeInk bounded HTTP response-header compatibility patch")
