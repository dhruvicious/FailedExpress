#pragma once
#include "layer.hpp"
#include "route.hpp"
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace express {

struct RouterOptions {
  bool caseSensitive = false;
  bool mergeParams = false;
  bool strict = false;
};

using ParamCallback =
    std::function<void(Request &req, Response &res, NextFunction next,
                       std::string_view value, std::string_view name)>;

class Router {
public:
  Router(const RouterOptions &options = RouterOptions());
  ~Router();

  struct RadixNode;
  std::unique_ptr<RadixNode> radixRoot;

  std::vector<std::unique_ptr<Layer>> stack;
  std::unordered_map<std::string, std::vector<ParamCallback>> params;
  RouterOptions opts;

  Router &param(std::string_view name, ParamCallback fn);

  void handle(Request &req, Response &res, NextFunction callback);

  Router &use(const std::string &path, Middleware fn);
  Router &use(Middleware fn) { return use("/", fn); }

  Router &use(const std::string &path, std::shared_ptr<Router> router);
  Router &use(std::shared_ptr<Router> router) { return use("/", router); }

  Router &use(const std::string &path, ErrorMiddleware fn);
  Router &use(ErrorMiddleware fn) { return use("/", fn); }

  Route *route(const std::string &path);

  Router &all(const std::string &path, Middleware fn);
  Router &get(const std::string &path, Middleware fn);
  Router &post(const std::string &path, Middleware fn);
  Router &put(const std::string &path, Middleware fn);
  Router &del(const std::string &path, Middleware fn);

private:
  void processParams(Layer *layer, Request &req, Response &res,
                     NextFunction done);
};

} // namespace express
