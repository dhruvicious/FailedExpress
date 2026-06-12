#include "utils.hpp"
#include "utils/mime.hpp"
#include "utils/sha1.hpp"

#include <cstdint>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>

namespace express {
namespace utils {

const std::vector<std::string> methods = {
    "acl",      "bind",      "checkout",   "connect",    "copy",
    "delete",   "get",       "head",       "link",       "lock",
    "m-search", "merge",     "mkactivity", "mkcalendar", "mkcol",
    "move",     "notify",    "options",    "patch",      "post",
    "propfind", "proppatch", "purge",      "put",        "rebind",
    "report",   "search",    "source",     "subscribe",  "trace",
    "unbind",   "unlink",    "unlock",     "unsubscribe"};

std::string etag(const std::string &body, const std::string &) {
  if (body.empty())
    return "\"0-2jmj7l5rSw0yVb/vlWAYkK/YBwk\"";
  return "\"" + std::to_string(body.length()) + "-" + sha1(body).substr(0, 27) +
         "\"";
}

std::string wetag(const std::string &body, const std::string &encoding) {
  return "W/" + etag(body, encoding);
}

ETagFunction compileETag(const std::string &val) {
  if (val == "weak")
    return wetag;
  if (val == "strong")
    return etag;
  throw std::invalid_argument("unknown value for etag function: " + val);
}

ETagFunction compileETag(bool val) {
  if (val)
    return wetag;
  return nullptr;
}

NormalizedType acceptParams(std::string_view str) {
  NormalizedType ret;
  size_t colonIndex = str.find(';');
  size_t index = (colonIndex == std::string::npos) ? str.length() : colonIndex;

  ret.value = std::string(str.substr(0, index));
  ret.value.erase(0, ret.value.find_first_not_of(" \t"));
  ret.value.erase(ret.value.find_last_not_of(" \t") + 1);

  while (index < str.length()) {
    size_t splitIndex = str.find('=', index);
    if (splitIndex == std::string::npos)
      break;

    colonIndex = str.find(';', index);
    size_t endIndex =
        (colonIndex == std::string::npos) ? str.length() : colonIndex;

    if (splitIndex > endIndex) {
      index = str.rfind(';', splitIndex - 1);
      if (index == std::string::npos)
        break;
      index += 1;
      continue;
    }

    std::string key(str.substr(index, splitIndex - index));
    std::string value(str.substr(splitIndex + 1, endIndex - (splitIndex + 1)));

    key.erase(0, key.find_first_not_of(" \t;"));
    key.erase(key.find_last_not_of(" \t") + 1);
    value.erase(0, value.find_first_not_of(" \t"));
    value.erase(value.find_last_not_of(" \t") + 1);

    if (key == "q") {
      try {
        ret.quality = std::stod(value);
      } catch (...) {
      }
    } else {
      ret.params[key] = value;
    }

    index = endIndex + 1;
  }

  return ret;
}

NormalizedType normalizeType(std::string_view type) {
  if (type.find('/') != std::string::npos) {
    return acceptParams(type);
  }

  NormalizedType ret;
  ret.value = mimeLookup(type);
  return ret;
}

std::vector<NormalizedType>
normalizeTypes(const std::vector<std::string> &types) {
  std::vector<NormalizedType> result;
  for (const auto &type : types) {
    result.push_back(normalizeType(type));
  }
  return result;
}

static std::string urlDecode(const std::string &str) {
  std::string ret;
  for (size_t i = 0; i < str.length(); i++) {
    if (str[i] == '%' && i + 2 < str.length()) {
      int value;
      std::istringstream is(str.substr(i + 1, 2));
      if (is >> std::hex >> value) {
        ret += static_cast<char>(value);
        i += 2;
      } else {
        ret += '%';
      }
    } else if (str[i] == '+') {
      ret += ' ';
    } else {
      ret += str[i];
    }
  }
  return ret;
}

static nlohmann::json parseExtendedQueryString(const std::string &str) {
  nlohmann::json result = nlohmann::json::object();
  size_t start = 0;

  while (start < str.length()) {
    size_t end = str.find('&', start);
    if (end == std::string::npos)
      end = str.length();

    std::string pair = str.substr(start, end - start);
    size_t eq = pair.find('=');
    std::string key = (eq != std::string::npos) ? pair.substr(0, eq) : pair;
    std::string val = (eq != std::string::npos) ? pair.substr(eq + 1) : "";

    key = urlDecode(key);
    val = urlDecode(val);

    std::vector<std::string> keys;
    size_t kEnd = key.find('[');
    if (kEnd == std::string::npos) {
      keys.push_back(key);
    } else {
      keys.push_back(key.substr(0, kEnd));
      while (kEnd != std::string::npos) {
        size_t nextClose = key.find(']', kEnd);
        if (nextClose != std::string::npos) {
          keys.push_back(key.substr(kEnd + 1, nextClose - kEnd - 1));
          kEnd = key.find('[', nextClose);
        } else {
          break;
        }
      }
    }

    nlohmann::json *current = &result;
    for (size_t i = 0; i < keys.size(); ++i) {
      std::string k = keys[i];
      if (i == keys.size() - 1) {
        if (k.empty()) {
          if (!current->is_array()) {
            nlohmann::json newArr = nlohmann::json::array();
            if (current->is_object() && !current->empty()) {
              newArr.push_back(*current);
            }
            *current = newArr;
          }
          current->push_back(val);
        } else {
          (*current)[k] = val;
        }
      } else {
        if (k.empty()) {
          if (!current->is_array())
            *current = nlohmann::json::array();
          current->push_back(nlohmann::json::object());
          current = &current->back();
        } else {
          if (!current->contains(k) || !(*current)[k].is_object()) {
            (*current)[k] = nlohmann::json::object();
          }
          current = &((*current)[k]);
        }
      }
    }

    start = end + 1;
  }
  return result;
}

static nlohmann::json parseSimpleQueryString(const std::string &str) {
  nlohmann::json result = nlohmann::json::object();
  size_t start = 0;

  while (start < str.length()) {
    size_t end = str.find('&', start);
    if (end == std::string::npos)
      end = str.length();

    std::string pair = str.substr(start, end - start);
    size_t eq = pair.find('=');
    std::string key =
        urlDecode((eq != std::string::npos) ? pair.substr(0, eq) : pair);
    std::string val =
        (eq != std::string::npos) ? urlDecode(pair.substr(eq + 1)) : "";

    if (!key.empty()) {
      result[key] = val;
    }

    start = end + 1;
  }
  return result;
}

QueryParserFunction compileQueryParser(const std::string &val) {
  if (val == "simple") {
    return parseSimpleQueryString;
  }
  if (val == "extended") {
    return parseExtendedQueryString;
  }
  throw std::invalid_argument("unknown value for query parser function: " +
                              val);
}

QueryParserFunction compileQueryParser(bool val) {
  if (val)
    return parseExtendedQueryString;
  return nullptr;
}

struct Subnet {
  uint32_t ip;
  uint32_t mask;
};

static uint32_t parseIPv4(const std::string &ipStr) {
  uint32_t ip = 0;
  int parts = 0;
  size_t start = 0;
  for (int i = 0; i < 4; ++i) {
    size_t end = ipStr.find('.', start);
    if (end == std::string::npos)
      end = ipStr.length();
    try {
      int part = std::stoi(ipStr.substr(start, end - start));
      ip = (ip << 8) | (part & 0xFF);
      parts++;
    } catch (...) {
    }
    start = end + 1;
  }
  return (parts == 4) ? ip : 0;
}

TrustFunction compileTrust(bool val) {
  if (val) {
    return [](const std::string &, int) { return true; };
  }
  return [](const std::string &, int) { return false; };
}

TrustFunction compileTrust(int val) {
  return [val](const std::string &, int i) { return i < val; };
}

TrustFunction compileTrust(const std::string &val) {
  std::vector<Subnet> trustedSubnets;
  std::stringstream ss(val);
  std::string block;

  while (std::getline(ss, block, ',')) {
    block.erase(0, block.find_first_not_of(" \t"));
    block.erase(block.find_last_not_of(" \t") + 1);

    Subnet s = {0, 0};
    size_t slash = block.find('/');
    if (slash != std::string::npos) {
      s.ip = parseIPv4(block.substr(0, slash));
      try {
        int bits = std::stoi(block.substr(slash + 1));
        if (bits == 0) {
          s.mask = 0;
        } else if (bits >= 32) {
          s.mask = 0xFFFFFFFF;
        } else {
          s.mask = static_cast<uint32_t>(~((1u << (32 - bits)) - 1));
        }
      } catch (...) {
        s.mask = 0xFFFFFFFF;
      }
    } else {
      s.ip = parseIPv4(block);
      s.mask = 0xFFFFFFFF;
    }
    trustedSubnets.push_back(s);
  }

  return [trustedSubnets](const std::string &addr, int) {
    uint32_t ip = parseIPv4(addr);
    for (const auto &subnet : trustedSubnets) {
      if ((ip & subnet.mask) == (subnet.ip & subnet.mask))
        return true;
    }
    return false;
  };
}

std::string setCharset(const std::string &type, const std::string &charset) {
  if (type.empty() || charset.empty())
    return type;

  NormalizedType parsed = acceptParams(type);
  parsed.params["charset"] = charset;

  std::string formatted = parsed.value;
  for (const auto &param : parsed.params) {
    formatted += "; " + param.first + "=" + param.second;
  }

  return formatted;
}

std::string statusText(int code) {
  switch (code) {
  case 100:
    return "Continue";
  case 101:
    return "Switching Protocols";
  case 200:
    return "OK";
  case 201:
    return "Created";
  case 202:
    return "Accepted";
  case 204:
    return "No Content";
  case 206:
    return "Partial Content";
  case 301:
    return "Moved Permanently";
  case 302:
    return "Found";
  case 304:
    return "Not Modified";
  case 400:
    return "Bad Request";
  case 401:
    return "Unauthorized";
  case 403:
    return "Forbidden";
  case 404:
    return "Not Found";
  case 405:
    return "Method Not Allowed";
  case 406:
    return "Not Acceptable";
  case 408:
    return "Request Timeout";
  case 409:
    return "Conflict";
  case 410:
    return "Gone";
  case 413:
    return "Payload Too Large";
  case 416:
    return "Range Not Satisfiable";
  case 422:
    return "Unprocessable Entity";
  case 429:
    return "Too Many Requests";
  case 500:
    return "Internal Server Error";
  case 501:
    return "Not Implemented";
  case 502:
    return "Bad Gateway";
  case 503:
    return "Service Unavailable";
  default:
    return "Unknown";
  }
}

} // namespace utils
} // namespace express
