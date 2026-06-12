#include "utils/sha1.hpp"
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace express {
namespace utils {

static uint32_t left_rotate(uint32_t value, size_t count) {
  return (value << count) | (value >> (32 - count));
}

std::string sha1(const std::string &data) {
  uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476,
           h4 = 0xC3D2E1F0;

  std::string padded = data;
  uint64_t ml = padded.length() * 8;
  padded += (char)0x80;
  while ((padded.length() % 64) != 56)
    padded += (char)0x00;

  for (int i = 7; i >= 0; --i)
    padded += (char)((ml >> (i * 8)) & 0xFF);

  for (size_t offset = 0; offset < padded.length(); offset += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      w[i] = ((uint32_t)(uint8_t)padded[offset + i * 4 + 0] << 24) |
             ((uint32_t)(uint8_t)padded[offset + i * 4 + 1] << 16) |
             ((uint32_t)(uint8_t)padded[offset + i * 4 + 2] << 8) |
             ((uint32_t)(uint8_t)padded[offset + i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
      w[i] = left_rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }

    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;

    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | ((~b) & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6;
      }
      uint32_t temp = left_rotate(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = left_rotate(b, 30);
      b = a;
      a = temp;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
  }

  std::stringstream ss;
  ss << std::hex << std::setfill('0') << std::setw(8) << h0 << std::setw(8)
     << h1 << std::setw(8) << h2 << std::setw(8) << h3 << std::setw(8) << h4;
  return ss.str();
}
} // namespace utils
} // namespace express
