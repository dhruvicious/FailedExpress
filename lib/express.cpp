#include "express.hpp"
#include <cstdio>
#include <filesystem>

namespace express {

std::shared_ptr<Application> express() {
  return std::make_shared<Application>();
}

std::shared_ptr<Router> createRouter(const RouterOptions &options) {
  return std::make_shared<Router>(options);
}

static std::string urlDecode(const std::string &str) {
  std::string ret;
  char ch;
  unsigned int ii;
  for (size_t i = 0; i < str.length(); i++) {
    if (str[i] == '%') {
      if (i + 2 < str.length() &&
          std::sscanf(str.substr(i + 1, 2).c_str(), "%x", &ii) == 1) {
        ch = static_cast<char>(ii);
        ret += ch;
        i += 2;
      } else {
        ret += str[i];
      }
    } else if (str[i] == '+') {
      ret += ' ';
    } else {
      ret += str[i];
    }
  }
  return ret;
}

Middleware json() {
  return [](Request &req, Response &res, NextFunction next) {
    std::string cType = req.get("content-type");
    if (!req.body.empty() &&
        cType.find("application/json") != std::string::npos) {
      try {
        req.bodyJson = nlohmann::json::parse(req.body);
      } catch (const nlohmann::json::parse_error &e) {
        res.status(400).send("{\"error\":\"Invalid JSON payload structure\"}");
        return;
      } catch (...) {
        res.status(400).send("{\"error\":\"Invalid JSON payload structure\"}");
        return;
      }
    }
    if (next)
      next("");
  };
}

Middleware raw() {
  return [](Request &req, Response &res, NextFunction next) {
    std::string cType = req.get("content-type");
    if (!req.body.empty() &&
        cType.find("application/octet-stream") != std::string::npos) {
      req.bodyJson = nlohmann::json::binary(
          std::vector<std::uint8_t>(req.body.begin(), req.body.end()));
    }
    if (next)
      next("");
  };
}

Middleware text() {
  return [](Request &req, Response &res, NextFunction next) {
    std::string cType = req.get("content-type");
    if (!req.body.empty() && cType.find("text/plain") != std::string::npos) {
      req.bodyJson = req.body;
    }
    if (next)
      next("");
  };
}

Middleware urlencoded() {
  return [](Request &req, Response &res, NextFunction next) {
    std::string cType = req.get("content-type");
    if (!req.body.empty() &&
        cType.find("application/x-www-form-urlencoded") != std::string::npos) {
      req.bodyJson = nlohmann::json::object();
      size_t start = 0;
      while (start < req.body.length()) {
        size_t end = req.body.find('&', start);
        if (end == std::string::npos)
          end = req.body.length();
        std::string pair = req.body.substr(start, end - start);
        size_t eq = pair.find('=');
        if (eq != std::string::npos) {
          std::string key = urlDecode(pair.substr(0, eq));
          std::string val = urlDecode(pair.substr(eq + 1));
          req.bodyJson[key] = val;
        } else if (!pair.empty()) {
          req.bodyJson[urlDecode(pair)] = "";
        }
        start = end + 1;
      }
    }
    if (next)
      next("");
  };
}

Middleware serveStatic(const std::string &root) {
  std::error_code rootEc;
  std::filesystem::path absRoot = std::filesystem::absolute(root);
  std::filesystem::path canonRoot =
      std::filesystem::weakly_canonical(absRoot, rootEc);
  std::string rootPath = rootEc ? absRoot.string() : canonRoot.string();

  return [rootPath](Request &req, Response &res, NextFunction next) {
    if (req.method != "GET" && req.method != "HEAD") {
      if (next)
        next("");
      return;
    }

    std::string reqPath = req.url;
    auto qpos = reqPath.find('?');
    if (qpos != std::string::npos)
      reqPath = reqPath.substr(0, qpos);

    std::string decodedPath = urlDecode(reqPath);
    std::string relativePath = decodedPath;
    if (!relativePath.empty() && relativePath[0] == '/') {
      relativePath = relativePath.substr(1);
    }

    std::filesystem::path fullPath =
        std::filesystem::path(rootPath) / relativePath;

    std::error_code ec;
    std::filesystem::path canonicalFull =
        std::filesystem::weakly_canonical(fullPath, ec);
    if (ec || canonicalFull.string().find(rootPath) != 0) {
      if (next)
        next("");
      return;
    }

    if (std::filesystem::is_directory(canonicalFull)) {
      if (req.url.empty() || req.url.back() != '/') {
        res.redirect(req.url + "/");
        return;
      }
      canonicalFull /= "index.html";
    }

    if (std::filesystem::exists(canonicalFull) &&
        std::filesystem::is_regular_file(canonicalFull)) {
      res.sendFile(canonicalFull.string());
    } else {
      if (next)
        next("");
    }
  };
}

} // namespace express
