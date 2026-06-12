#pragma once
#include "request.hpp"
#include "response.hpp"
#include <functional>
#include <memory>
#include <regex>
#include <string>
#include <unordered_map>
#include <vector>

namespace express {

class Route;

using NextFunction = std::function<void(const std::string &err)>;
using Middleware =
    std::function<void(Request &req, Response &res, NextFunction next)>;
using ErrorMiddleware = std::function<void(const std::string &err, Request &req,
                                           Response &res, NextFunction next)>;

struct LayerOptions {
  bool sensitive = false;
  bool strict = false;
  bool end = false;
};

class Layer {
public:
  Layer(const std::string &path, const LayerOptions &options, Middleware fn);
  Layer(const std::string &path, const LayerOptions &options,
        ErrorMiddleware fn);
  ~Layer();

  bool match(const std::string &path);
  void handleRequest(Request &req, Response &res, NextFunction next);
  void handleError(const std::string &error, Request &req, Response &res,
                   NextFunction next);

  Middleware handleFn;
  ErrorMiddleware errorHandleFn;
  bool isErrorHandler = false;

  std::string name;
  std::string path;
  std::string pathPattern;
  std::unordered_map<std::string, std::string> params;
  std::vector<std::string> keys;
  std::string method;

  std::unique_ptr<Route> route;
  bool slash = false;

private:
  std::regex regex;
  bool fastStar = false;
  bool fastSlash = false;
  LayerOptions opts;

  void compilePath(const std::string &p);
};

} // namespace express
