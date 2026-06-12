#pragma once

#include "utils.hpp"
#include <functional>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace express {

class Response;
class Application;

class Request {
public:
  Application *app = nullptr;
  std::string method;
  std::string url;
  std::string originalUrl;

  std::unordered_map<std::string, std::string> params;
  std::string baseUrl;
  void *route = nullptr;

  utils::HeaderMap<std::string> headers;

  std::string socketRemoteAddress;
  bool socketEncrypted = false;

  std::string body;
  nlohmann::json bodyJson;

  Response *res = nullptr;

  std::function<bool(const std::string &, int)> trustProxyFn =
      [](const std::string &, int) { return false; };
  utils::QueryParserFunction queryParserFn;
  int subdomainOffset = 2;

  Request() = default;
  ~Request() { std::cout << "[DEBUG] Request destroyed" << std::endl; }

  std::string get(std::string_view name) const;
  std::string header(std::string_view name) const { return get(name); }

  bool is(std::string_view type) const;
  bool is(const std::vector<std::string> &types) const;

  std::string protocol() const;
  bool secure() const;
  std::string ip() const;
  std::vector<std::string> ips() const;
  std::vector<std::string> subdomains() const;
  std::string path() const;
  std::string host() const;
  std::string hostname() const;
  bool fresh() const;
  bool stale() const { return !fresh(); }
  bool xhr() const;
  nlohmann::json query() const;

  std::string accepts(const std::vector<std::string> &types) const;
  std::string accepts(const std::string &type) const;
  std::string acceptsEncodings(const std::vector<std::string> &encodings) const;
  std::string acceptsCharsets(const std::vector<std::string> &charsets) const;
  std::string acceptsLanguages(const std::vector<std::string> &languages) const;

private:
  std::vector<std::string> getAddrs() const;
};

} // namespace express
