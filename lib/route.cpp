#include "route.hpp"
#include <algorithm>
#include <cctype>

namespace express {

Route::Route(const std::string &p) : path(p) {}

bool Route::_handlesMethod(const std::string &method) const {
  if (methods.count("_all"))
    return true;

  std::string name = method;
  std::transform(name.begin(), name.end(), name.begin(), ::tolower);

  if (name == "head" && !methods.count("head")) {
    name = "get";
  }

  return methods.count(name) > 0;
}

std::vector<std::string> Route::_methods() const {
  std::vector<std::string> m;
  for (const auto &kv : methods) {
    if (kv.first != "_all")
      m.push_back(kv.first);
  }
  if (methods.count("get") && !methods.count("head")) {
    m.push_back("head");
  }
  for (auto &s : m) {
    std::transform(s.begin(), s.end(), s.begin(), ::toupper);
  }
  return m;
}

struct RouteDispatchState {
  size_t idx = 0;
  std::string method;
  Request *req;
  Response *res;
  NextFunction done;
  Route *route;
};

void Route::dispatch(Request &req, Response &res, NextFunction done) {
  if (stack.empty()) {
    if (done)
      done("");
    return;
  }

  std::string method = req.method;
  std::transform(method.begin(), method.end(), method.begin(), ::tolower);
  if (method == "head" && !methods.count("head"))
    method = "get";

  req.route = this;

  auto state = std::make_shared<RouteDispatchState>();
  state->method = method;
  state->req = &req;
  state->res = &res;
  state->done = done;
  state->route = this;

  auto nextFnPtr = std::make_shared<NextFunction>();
  auto weakNextFn = std::weak_ptr<NextFunction>(nextFnPtr);
  *nextFnPtr = [state, weakNextFn](const std::string &err) {
    if (err == "route") {
      if (state->done)
        state->done("");
      return;
    }
    if (err == "router") {
      if (state->done)
        state->done(err);
      return;
    }

    if (state->idx >= state->route->stack.size()) {
      if (state->done)
        state->done(err);
      return;
    }

    Layer *layer = nullptr;
    bool match = false;

    while (!match && state->idx < state->route->stack.size()) {
      layer = state->route->stack[state->idx++].get();
      match = layer->method.empty() || layer->method == state->method ||
              layer->method == "_all";
    }

    if (!match) {
      if (state->done)
        state->done(err);
      return;
    }

    auto nextFn = weakNextFn.lock();
    if (!nextFn)
      return;

    if (!err.empty()) {
      layer->handleError(err, *(state->req), *(state->res), *nextFn);
    } else {
      layer->handleRequest(*(state->req), *(state->res), *nextFn);
    }
  };

  (*nextFnPtr)("");
}

Route &Route::all(Middleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "_all";
  methods["_all"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

Route &Route::get(Middleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "get";
  methods["get"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

Route &Route::post(Middleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "post";
  methods["post"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

Route &Route::put(Middleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "put";
  methods["put"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

Route &Route::del(Middleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "delete";
  methods["delete"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

Route &Route::all(ErrorMiddleware handler) {
  LayerOptions opts;
  auto layer = std::make_unique<Layer>("/", opts, handler);
  layer->method = "_all";
  methods["_all"] = true;
  stack.push_back(std::move(layer));
  return *this;
}

} // namespace express
