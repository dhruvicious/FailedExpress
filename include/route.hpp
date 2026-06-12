#pragma once
#include "layer.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace express {

class Route {
public:
  Route(const std::string &path);
  ~Route() = default;

  std::string path;
  std::vector<std::unique_ptr<Layer>> stack;
  std::unordered_map<std::string, bool> methods;

  bool _handlesMethod(const std::string &method) const;
  std::vector<std::string> _methods() const;
  void dispatch(Request &req, Response &res, NextFunction done);

  Route &all(Middleware handler);
  Route &get(Middleware handler);
  Route &post(Middleware handler);
  Route &put(Middleware handler);
  Route &del(Middleware handler);

  Route &all(ErrorMiddleware handler);
};

} // namespace express
