#include "request.hpp"
#include "response.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace express {

std::string Request::get(std::string_view name) const {
  if (name == "referer" || name == "referrer" || name == "Referer" ||
      name == "Referrer") {
    auto it = headers.find("referrer");
    if (it != headers.end())
      return it->second;
    it = headers.find("referer");
    if (it != headers.end())
      return it->second;
    return "";
  }

  auto it = headers.find(std::string(name));
  if (it != headers.end())
    return it->second;
  return "";
}

std::string Request::protocol() const {
  std::string proto = socketEncrypted ? "https" : "http";

  if (!trustProxyFn(socketRemoteAddress, 0)) {
    return proto;
  }

  std::string header = get("x-forwarded-proto");
  if (header.empty())
    return proto;

  size_t index = header.find(',');
  if (index != std::string::npos) {
    std::string first = header.substr(0, index);
    first.erase(first.find_last_not_of(" \t") + 1);
    return first;
  }

  header.erase(0, header.find_first_not_of(" \t"));
  header.erase(header.find_last_not_of(" \t") + 1);
  return header;
}

bool Request::secure() const { return protocol() == "https"; }

std::vector<std::string> Request::getAddrs() const {
  std::vector<std::string> addrs;
  addrs.push_back(socketRemoteAddress);

  std::string xff = get("x-forwarded-for");
  if (!xff.empty()) {
    std::vector<std::string> xffAddrs;
    std::stringstream ss(xff);
    std::string ip;
    while (std::getline(ss, ip, ',')) {
      ip.erase(0, ip.find_first_not_of(" \t"));
      ip.erase(ip.find_last_not_of(" \t") + 1);
      if (!ip.empty())
        xffAddrs.push_back(ip);
    }
    for (auto it = xffAddrs.rbegin(); it != xffAddrs.rend(); ++it) {
      addrs.push_back(*it);
    }
  }
  return addrs;
}

std::string Request::ip() const {
  auto addrs = getAddrs();
  for (size_t i = 0; i < addrs.size(); ++i) {
    if (!trustProxyFn(addrs[i], i)) {
      return addrs[i];
    }
  }
  return addrs.empty() ? "" : addrs.back();
}

std::vector<std::string> Request::ips() const {
  auto addrs = getAddrs();
  std::vector<std::string> result;
  for (size_t i = 1; i < addrs.size(); ++i) {
    if (trustProxyFn(addrs[i - 1], i - 1)) {
      result.insert(result.begin(), addrs[i]);
    } else {
      break;
    }
  }
  return result;
}

std::string Request::host() const {
  std::string val = get("x-forwarded-host");

  if (val.empty() || !trustProxyFn(socketRemoteAddress, 0)) {
    val = get("host");
  } else {
    size_t index = val.find(',');
    if (index != std::string::npos) {
      val = val.substr(0, index);
      val.erase(val.find_last_not_of(" \t") + 1);
    }
  }

  return val;
}

std::string Request::hostname() const {
  std::string h = host();
  if (h.empty())
    return "";

  size_t offset = 0;
  if (h[0] == '[') {
    size_t closeBracket = h.find(']');
    if (closeBracket != std::string::npos) {
      offset = closeBracket + 1;
    }
  }
  size_t index = h.find(':', offset);

  if (index != std::string::npos) {
    return h.substr(0, index);
  }
  return h;
}

std::vector<std::string> Request::subdomains() const {
  std::string h = hostname();
  if (h.empty())
    return {};

  bool isIp = true;
  for (char c : h) {
    if (!std::isdigit(c) && c != '.' && c != ':' && c != '[' && c != ']') {
      isIp = false;
      break;
    }
  }
  if (isIp)
    return {};

  std::vector<std::string> parts;
  std::stringstream ss(h);
  std::string part;
  while (std::getline(ss, part, '.')) {
    parts.push_back(part);
  }

  std::reverse(parts.begin(), parts.end());

  if (subdomainOffset >= parts.size())
    return {};
  return std::vector<std::string>(parts.begin() + subdomainOffset, parts.end());
}

std::string Request::path() const {
  size_t index = url.find('?');
  if (index != std::string::npos) {
    return url.substr(0, index);
  }
  return url;
}

nlohmann::json Request::query() const {
  if (!queryParserFn)
    return nlohmann::json::object();

  size_t index = url.find('?');
  if (index == std::string::npos) {
    return queryParserFn("");
  }

  return queryParserFn(url.substr(index + 1));
}

bool Request::xhr() const {
  std::string val = get("x-requested-with");
  std::string lc = val;
  std::transform(lc.begin(), lc.end(), lc.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return lc == "xmlhttprequest";
}

bool Request::is(std::string_view type) const {
  return is(std::vector<std::string>{std::string(type)});
}

bool Request::is(const std::vector<std::string> &types) const {
  std::string contentType = get("content-type");
  if (contentType.empty())
    return false;

  std::string mime = contentType.substr(0, contentType.find(';'));

  for (const auto &t : types) {
    std::string normalized = utils::normalizeType(t).value;
    if (normalized == mime)
      return true;

    if (!normalized.empty() && normalized.back() == '*') {
      std::string prefix = normalized.substr(0, normalized.length() - 1);
      if (mime.find(prefix) == 0)
        return true;
    }
  }

  return false;
}

bool Request::fresh() const {
  if (method != "GET" && method != "HEAD")
    return false;
  if (!res)
    return false;

  int status = res->statusCode;
  if ((status >= 200 && status < 300) || status == 304) {
    std::string reqEtag = get("if-none-match");
    std::string reqModified = get("if-modified-since");
    std::string resEtag = res->get("etag");
    std::string resModified = res->get("last-modified");

    if (reqEtag.empty() && reqModified.empty())
      return false;

    if (!reqEtag.empty()) {
      if (reqEtag == "*")
        return true;

      auto cleanEtag = [](const std::string &e) -> std::string {
        if (e.size() >= 2 && e[0] == 'W' && e[1] == '/')
          return e.substr(2);
        return e;
      };

      std::string cleanRes = cleanEtag(resEtag);
      std::istringstream ss(reqEtag);
      std::string token;
      bool matched = false;
      while (std::getline(ss, token, ',')) {
        token.erase(0, token.find_first_not_of(" \t"));
        token.erase(token.find_last_not_of(" \t") + 1);
        if (cleanEtag(token) == cleanRes) {
          matched = true;
          break;
        }
      }
      if (!matched)
        return false;
    }

    if (!reqModified.empty() && !resModified.empty()) {
      if (reqModified != resModified)
        return false;
    }

    return true;
  }

  return false;
}

std::string Request::accepts(const std::vector<std::string> &types) const {
  std::string accept = get("accept");
  if (accept.empty() && !types.empty())
    return types[0];

  struct AcceptEntry {
    std::string type;
    float q = 1.0f;
  };
  std::vector<AcceptEntry> parsed;

  std::stringstream ss(accept);
  std::string item;
  while (std::getline(ss, item, ',')) {
    item.erase(0, item.find_first_not_of(" \t"));
    item.erase(item.find_last_not_of(" \t") + 1);
    if (item.empty())
      continue;

    size_t semi = item.find(';');
    AcceptEntry entry;
    if (semi != std::string::npos) {
      entry.type = item.substr(0, semi);
      std::string params = item.substr(semi + 1);
      size_t qPos = params.find("q=");
      if (qPos != std::string::npos) {
        try {
          entry.q = std::stof(params.substr(qPos + 2));
        } catch (...) {
        }
      }
    } else {
      entry.type = item;
    }
    parsed.push_back(entry);
  }

  std::sort(
      parsed.begin(), parsed.end(),
      [](const AcceptEntry &a, const AcceptEntry &b) { return a.q > b.q; });

  for (const auto &p : parsed) {
    for (const auto &t : types) {
      std::string norm = utils::normalizeType(t).value;
      if (p.type == "*/*" || p.type == norm ||
          (!p.type.empty() && p.type.back() == '*' &&
           norm.find(p.type.substr(0, p.type.length() - 1)) == 0)) {
        return t;
      }
    }
  }

  return "";
}

std::string Request::accepts(const std::string &type) const {
  return accepts(std::vector<std::string>{type});
}

std::string
Request::acceptsEncodings(const std::vector<std::string> &encodings) const {
  std::string accept = get("accept-encoding");
  if (accept.empty() && !encodings.empty())
    return encodings[0];
  for (const auto &enc : encodings) {
    if (accept.find(enc) != std::string::npos)
      return enc;
  }
  return "";
}

std::string
Request::acceptsCharsets(const std::vector<std::string> &charsets) const {
  std::string accept = get("accept-charset");
  if (accept.empty() && !charsets.empty())
    return charsets[0];
  for (const auto &ch : charsets) {
    if (accept.find(ch) != std::string::npos)
      return ch;
  }
  return "";
}

std::string
Request::acceptsLanguages(const std::vector<std::string> &languages) const {
  std::string accept = get("accept-language");
  if (accept.empty() && !languages.empty())
    return languages[0];
  for (const auto &lang : languages) {
    if (accept.find(lang) != std::string::npos)
      return lang;
  }
  return "";
}

} // namespace express
