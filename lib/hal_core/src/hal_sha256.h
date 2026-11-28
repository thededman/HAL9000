#pragma once
// SHA-256 and HMAC-SHA256, small and with no library behind them, so that HAL Zero (Linux) and
// the door board (ESP32) prove things to each other with the same few lines. Checked against
// the standard's own examples and RFC 4231 in test/test_door.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace hal {

std::array<uint8_t, 32> sha256(const uint8_t* data, size_t len);
inline std::array<uint8_t, 32> sha256(const std::string& s) {
  return sha256(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}
// `key` and `message` are bytes (a std::string may hold any).
std::array<uint8_t, 32> hmacSha256(const std::string& key, const std::string& message);

std::string toHex(const uint8_t* bytes, size_t n);          // lower case
bool fromHex(const std::string& hex, std::string* bytes);   // either case; false for anything else
// Are they the same? Takes as long whether they differ at the first byte or the last, so the
// time it takes tells a guesser nothing.
bool sameBytes(const std::string& a, const std::string& b);

}  // namespace hal
