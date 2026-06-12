#pragma once

#include "request.hpp"
#include "utils.hpp"
#include <functional>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace express {

struct CookieOptions {
  int maxAge = -1;
  bool signedCookie = false;
  std::string path = "/";
  bool httpOnly = false;
  bool secure = false;
  std::string domain = "";
  std::string sameSite = "";
};

class Request;
class Application;

class Response {
public:
  Application *app = nullptr;
  int statusCode = 200;
  utils::HeaderMap<std::vector<std::string>> headers;

  Request *req = nullptr;
  nlohmann::json locals = nlohmann::json::object();

  std::string body;
  bool finished = false;
  std::string streamFilePath;

  std::function<void(const std::string &)> _sendData;
  std::function<void(const std::string &)> _streamFile;
  std::function<void(const std::string &, const std::string &)> _writeHeader;
  std::function<void(const std::string &)> _writeStatus;

  utils::ETagFunction etagFn = utils::wetag;
  std::string secret = "";
  int jsonSpaces = 0;
  std::string jsonpCallbackName = "callback";

  using RenderFunction = std::function<void(
      const std::string &, const nlohmann::json &,
      std::function<void(const std::string &, const std::string &)>)>;
  RenderFunction appRenderFn;

  Response() = default;
  ~Response() { std::cout << "[DEBUG] Response destroyed" << std::endl; }

  Response &status(int code);
  Response &sendStatus(int code);

  std::string get(std::string_view field) const;
  Response &set(std::string_view field, const std::string &val);
  Response &set(std::string_view field, const std::vector<std::string> &vals);
  Response &set(const std::unordered_map<std::string, std::string> &fields);
  Response &header(std::string_view field, const std::string &val) {
    return set(field, val);
  }
  Response &append(std::string_view field, const std::string &val);
  Response &removeHeader(std::string_view field);
  Response &type(std::string_view type);
  Response &contentType(std::string_view t) { return type(t); }
  Response &links(const std::unordered_map<std::string, std::string> &links);
  Response &vary(std::string_view field);

  Response &cookie(const std::string &name, const std::string &value,
                   const CookieOptions &options = CookieOptions());
  Response &clearCookie(const std::string &name,
                        const CookieOptions &options = CookieOptions());

  Response &send(const std::string &chunk);
  Response &json(const nlohmann::json &obj);
  Response &jsonp(const nlohmann::json &obj);

  Response &location(const std::string &url);
  void redirect(const std::string &url);
  void redirect(int status, const std::string &url);

  void sendFile(const std::string &path);
  Response &attachment(const std::string &filename = "");
  void download(const std::string &path, const std::string &filename = "");

  void render(const std::string &view,
              const nlohmann::json &options = nlohmann::json::object());

  Response &
  format(const std::unordered_map<std::string, std::function<void()>> &obj);

  void end(const std::string &chunk = "");
};

} // namespace express
