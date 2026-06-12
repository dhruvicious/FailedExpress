#include "response.hpp"
#include "application.hpp"
#include "request.hpp"
#include "utils.hpp"
#include "utils/sha1.hpp"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace express {

namespace fs = std::filesystem;

Response &Response::status(int code) {
  if (code < 100 || code > 999) {
    throw std::out_of_range("Invalid status code");
  }
  statusCode = code;
  return *this;
}

Response &Response::sendStatus(int code) {
  status(code);
  type("txt");
  return send(std::to_string(code));
}

std::string Response::get(std::string_view field) const {
  auto it = headers.find(std::string(field));
  if (it != headers.end() && !it->second.empty()) {
    return it->second.front();
  }
  return "";
}

Response &Response::set(std::string_view field, const std::string &val) {
  if (field == "content-type" || field == "Content-Type") {
    std::string mime = utils::normalizeType(val).value;
    headers[std::string(field)] = {mime};
  } else {
    headers[std::string(field)] = {val};
  }
  return *this;
}

Response &Response::set(std::string_view field,
                        const std::vector<std::string> &vals) {
  headers[std::string(field)] = vals;
  return *this;
}

Response &
Response::set(const std::unordered_map<std::string, std::string> &fields) {
  for (const auto &kv : fields) {
    set(kv.first, kv.second);
  }
  return *this;
}

Response &Response::append(std::string_view field, const std::string &val) {
  headers[std::string(field)].push_back(val);
  return *this;
}

Response &Response::removeHeader(std::string_view field) {
  auto it = headers.find(std::string(field));
  if (it != headers.end()) {
    headers.erase(it);
  }
  return *this;
}

Response &Response::type(std::string_view t) {
  std::string mime = utils::mimeLookup(std::string(t));
  return set("Content-Type", mime);
}

Response &
Response::links(const std::unordered_map<std::string, std::string> &linksObj) {
  std::string linkStr = get("link");
  if (!linkStr.empty())
    linkStr += ", ";

  std::vector<std::string> parts;
  for (const auto &kv : linksObj) {
    parts.push_back("<" + kv.second + ">; rel=\"" + kv.first + "\"");
  }

  for (size_t i = 0; i < parts.size(); ++i) {
    linkStr += parts[i];
    if (i < parts.size() - 1)
      linkStr += ", ";
  }

  return set("Link", linkStr);
}

Response &Response::vary(std::string_view field) {
  std::string v = get("vary");
  if (v.empty()) {
    return set("Vary", std::string(field));
  }
  std::string fieldStr(field);
  std::istringstream ss(v);
  std::string token;
  while (std::getline(ss, token, ',')) {
    token.erase(0, token.find_first_not_of(" \t"));
    token.erase(token.find_last_not_of(" \t") + 1);
    if (token == fieldStr)
      return *this;
  }
  return set("Vary", v + ", " + fieldStr);
}

Response &Response::cookie(const std::string &name, const std::string &value,
                           const CookieOptions &options) {
  std::string val = value;
  if (options.signedCookie) {
    if (secret.empty())
      throw std::runtime_error("secret required for signed cookies");
    val = "s:" + val + "." + utils::sha1(val + secret);
  }

  std::string cookieStr = name + "=" + val;
  if (options.maxAge >= 0)
    cookieStr += "; Max-Age=" + std::to_string(options.maxAge / 1000);
  if (!options.domain.empty())
    cookieStr += "; Domain=" + options.domain;
  if (!options.path.empty())
    cookieStr += "; Path=" + options.path;
  if (options.httpOnly)
    cookieStr += "; HttpOnly";
  if (options.secure)
    cookieStr += "; Secure";
  if (!options.sameSite.empty())
    cookieStr += "; SameSite=" + options.sameSite;

  append("Set-Cookie", cookieStr);
  return *this;
}

Response &Response::clearCookie(const std::string &name,
                                const CookieOptions &options) {
  CookieOptions opts = options;
  opts.maxAge = 0;
  return cookie(name, "", opts);
}

void Response::end(const std::string &chunk) {
  if (finished)
    return;
  body += chunk;
  finished = true;
  if (_sendData) {
    _sendData(body);
  }
  _sendData = nullptr;
  _streamFile = nullptr;
  _writeHeader = nullptr;
  _writeStatus = nullptr;
  appRenderFn = nullptr;
}

Response &Response::send(const std::string &chunk) {
  std::string data = chunk;

  std::string cType = get("content-type");
  if (cType.empty()) {
    type("html");
  } else {
    set("Content-Type", utils::setCharset(cType, "utf-8"));
  }

  if (app && app->etagFn && get("etag").empty()) {
    std::string etag = app->etagFn(data, "utf-8");
    if (!etag.empty())
      set("ETag", etag);
  }

  if (req && req->fresh()) {
    status(304);
  }

  if (statusCode == 204 || statusCode == 304) {
    removeHeader("content-type");
    removeHeader("content-length");
    removeHeader("transfer-encoding");
    data = "";
  } else if (statusCode == 205) {
    set("Content-Length", "0");
    removeHeader("transfer-encoding");
    data = "";
  } else {
    set("Content-Length", std::to_string(data.length()));
  }

  if (_writeStatus) {
    _writeStatus(std::to_string(statusCode) + " " +
                 utils::statusText(statusCode));
  }

  if (_writeHeader) {
    for (const auto &kv : headers) {
      std::string headerName = kv.first;
      std::string lowerName = headerName;
      std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                     ::tolower);
      if (lowerName == "content-length")
        continue;

      for (const auto &val : kv.second) {
        _writeHeader(headerName, val);
      }
    }
  }

  if (req && req->method == "HEAD") {
    end();
  } else {
    end(data);
  }

  return *this;
}

Response &Response::json(const nlohmann::json &obj) {
  try {
    std::string output = (jsonSpaces > 0) ? obj.dump(jsonSpaces) : obj.dump();
    set("Content-Type", "application/json; charset=utf-8");
    send(output);
  } catch (const std::exception &e) {
    status(500).send("{\"error\":\"Failed to render JSON response\"}");
  }
  return *this;
}

Response &Response::jsonp(const nlohmann::json &obj) {
  std::string data = jsonSpaces > 0 ? obj.dump(jsonSpaces) : obj.dump();

  std::string callback;
  if (req && req->query().contains(jsonpCallbackName)) {
    auto cbObj = req->query()[jsonpCallbackName];
    if (cbObj.is_string())
      callback = cbObj.get<std::string>();
    else if (cbObj.is_array() && cbObj.size() > 0 && cbObj[0].is_string())
      callback = cbObj[0].get<std::string>();
  }

  if (get("content-type").empty()) {
    set("X-Content-Type-Options", "nosniff");
    set("Content-Type", "application/json");
  }

  if (!callback.empty()) {
    set("X-Content-Type-Options", "nosniff");
    set("Content-Type", "text/javascript");

    std::string cleanCb;
    for (char c : callback) {
      if (std::isalnum(c) || c == '[' || c == ']' || c == '$' || c == '.')
        cleanCb += c;
    }

    data = "/**/ typeof " + cleanCb + " === 'function' && " + cleanCb + "(" +
           data + ");";
  }

  return send(data);
}

Response &Response::location(const std::string &url) {
  return set("Location", url);
}

void Response::redirect(int status, const std::string &url) {
  std::string addr = location(url).get("location");
  std::string msg = "Redirecting to " + addr;

  format({{"text/plain",
           [this, msg, status]() { this->status(status).send(msg); }},
          {"text/html",
           [this, addr, msg, status]() {
             this->status(status).send("<!DOCTYPE html><html><body><p>" + msg +
                                       "</p></body></html>");
           }},
          {"default", [this, status]() { this->status(status).send(""); }}});
}

void Response::redirect(const std::string &url) { redirect(302, url); }

Response &Response::attachment(const std::string &filename) {
  if (!filename.empty()) {
    type(fs::path(filename).extension().string());
  }

  std::string disp = "attachment";
  if (!filename.empty())
    disp += "; filename=\"" + filename + "\"";
  return set("Content-Disposition", disp);
}

void Response::sendFile(const std::string &path) {
  if (get("content-type").empty()) {
    type(std::filesystem::path(path).extension().string());
  }

  streamFilePath = path;
  if (_streamFile) {
    finished = true;
    _streamFile(path);
  } else {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
      removeHeader("Content-Disposition");
      status(404).send("File not found");
      return;
    }
    std::string content((std::istreambuf_iterator<char>(file)),
                        std::istreambuf_iterator<char>());
    send(content);
  }
}

void Response::download(const std::string &path, const std::string &filename) {
  std::string name =
      filename.empty() ? fs::path(path).filename().string() : filename;
  attachment(name);
  sendFile(path);
}

void Response::render(const std::string &view, const nlohmann::json &options) {
  nlohmann::json opts = options;
  opts["_locals"] = locals;

  if (appRenderFn) {
    appRenderFn(view, opts,
                [this](const std::string &err, const std::string &html) {
                  if (!err.empty()) {
                    status(500).send(err);
                  } else {
                    send(html);
                  }
                });
  } else {
    status(500).send("No render engine configured");
  }
}

Response &Response::format(
    const std::unordered_map<std::string, std::function<void()>> &obj) {
  if (!req) {
    if (obj.count("default"))
      obj.at("default")();
    return *this;
  }

  std::vector<std::string> keys;
  for (const auto &kv : obj) {
    if (kv.first != "default")
      keys.push_back(kv.first);
  }

  std::string key = req->accepts(keys);
  vary("Accept");

  if (!key.empty() && obj.count(key)) {
    set("Content-Type", utils::normalizeType(key).value);
    obj.at(key)();
  } else if (obj.count("default")) {
    obj.at("default")();
  } else {
    status(406).send("Not Acceptable");
  }
  return *this;
}

} // namespace express
