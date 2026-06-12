#pragma once

#include <functional>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace express {
namespace utils {

struct CaseInsensitiveCompare {
  using is_transparent = void;
  bool operator()(std::string_view a, std::string_view b) const {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](unsigned char c1, unsigned char c2) {
                                          return std::tolower(c1) <
                                                 std::tolower(c2);
                                        });
  }
};

template <typename T>
using HeaderMap = std::map<std::string, T, CaseInsensitiveCompare>;

extern const std::vector<std::string> methods;

std::string etag(const std::string &body, const std::string &encoding = "");
std::string wetag(const std::string &body, const std::string &encoding = "");

using ETagFunction =
    std::function<std::string(const std::string &, const std::string &)>;

ETagFunction compileETag(const std::string &val);
ETagFunction compileETag(bool val);

struct NormalizedType {
  std::string value;
  double quality = 1.0;
  std::unordered_map<std::string, std::string> params;
};

NormalizedType acceptParams(std::string_view str);
NormalizedType normalizeType(std::string_view type);
std::vector<NormalizedType>
normalizeTypes(const std::vector<std::string> &types);

using QueryParserFunction = std::function<nlohmann::json(const std::string &)>;

QueryParserFunction compileQueryParser(const std::string &val);
QueryParserFunction compileQueryParser(bool val);

using TrustFunction = std::function<bool(const std::string &addr, int hop)>;

TrustFunction compileTrust(bool val);
TrustFunction compileTrust(int val);
TrustFunction compileTrust(const std::string &val);

std::string statusText(int code);

std::string setCharset(const std::string &type, const std::string &charset);

std::string mimeLookup(std::string_view type);
} // namespace utils
} // namespace express
