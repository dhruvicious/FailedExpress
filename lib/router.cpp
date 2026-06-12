#include "router.hpp"
#include <algorithm>

namespace express {

struct Router::RadixNode {
  std::unordered_map<std::string, std::unique_ptr<RadixNode>> children;
  std::unordered_map<std::string, std::unique_ptr<RadixNode>> paramChildren;
  std::unique_ptr<RadixNode> catchAllChild;

  std::vector<size_t> exactLayers;
  std::vector<size_t> prefixLayers;
};

static std::vector<std::string> splitPath(const std::string &path) {
  std::vector<std::string> segments;
  size_t start = 0;
  while (start < path.length()) {
    if (path[start] == '/') {
      start++;
      continue;
    }
    size_t end = path.find('/', start);
    if (end == std::string::npos)
      end = path.length();
    segments.push_back(path.substr(start, end - start));
    start = end;
  }
  return segments;
}

static void insertIntoRadix(Router::RadixNode *root, const std::string &pattern,
                            bool isEnd, size_t layerIdx) {
  if (pattern == "*" || pattern == "" || pattern == "/") {
    if (isEnd && pattern != "*") {
      root->exactLayers.push_back(layerIdx);
    } else {
      root->prefixLayers.push_back(layerIdx);
    }
    return;
  }

  auto segments = splitPath(pattern);
  Router::RadixNode *curr = root;

  for (const auto &seg : segments) {
    if (seg[0] == ':') {
      std::string pname = seg.substr(1);
      size_t p = pname.find('(');
      if (p != std::string::npos)
        pname = pname.substr(0, p);

      if (curr->paramChildren.find(pname) == curr->paramChildren.end()) {
        curr->paramChildren[pname] = std::make_unique<Router::RadixNode>();
      }
      curr = curr->paramChildren[pname].get();
    } else if (seg == "*") {
      if (!curr->catchAllChild)
        curr->catchAllChild = std::make_unique<Router::RadixNode>();
      curr = curr->catchAllChild.get();
    } else {
      if (curr->children.find(seg) == curr->children.end()) {
        curr->children[seg] = std::make_unique<Router::RadixNode>();
      }
      curr = curr->children[seg].get();
    }
  }

  if (isEnd) {
    curr->exactLayers.push_back(layerIdx);
  } else {
    curr->prefixLayers.push_back(layerIdx);
  }
}

static std::vector<std::string_view> splitPathView(std::string_view path) {
  std::vector<std::string_view> segments;
  size_t start = 0;
  while (start < path.length()) {
    if (path[start] == '/') {
      start++;
      continue;
    }
    size_t end = path.find('/', start);
    if (end == std::string_view::npos)
      end = path.length();
    segments.push_back(path.substr(start, end - start));
    start = end;
  }
  return segments;
}

struct MatchResult {
  size_t layerIndex;
  std::unordered_map<std::string, std::string> params;
  std::string matchedPath;
};

static void findMatches(
    Router::RadixNode *node, const std::vector<std::string_view> &segments,
    size_t segIdx,
    std::vector<std::pair<std::string_view, std::string_view>> &currentParams,
    std::string_view fullPath, std::vector<MatchResult> &results) {
  if (!node)
    return;

  auto buildParams = [&]() {
    std::unordered_map<std::string, std::string> p;
    for (const auto &kv : currentParams) {
      p[std::string(kv.first)] = std::string(kv.second);
    }
    return p;
  };

  size_t matchedEnd = 0;
  if (segIdx == 0) {
    matchedEnd = (!fullPath.empty() && fullPath[0] == '/') ? 1 : 0;
  } else {
    auto lastSeg = segments[segIdx - 1];
    matchedEnd = (lastSeg.data() - fullPath.data()) + lastSeg.length();
  }
  std::string_view currentMatchedPath = fullPath.substr(0, matchedEnd);

  for (size_t idx : node->prefixLayers) {
    results.push_back({idx, buildParams(), std::string(currentMatchedPath)});
  }

  if (segIdx == segments.size()) {
    for (size_t idx : node->exactLayers) {
      results.push_back({idx, buildParams(), std::string(currentMatchedPath)});
    }
    if (node->catchAllChild) {
      for (size_t idx : node->catchAllChild->prefixLayers) {
        results.push_back(
            {idx, buildParams(), std::string(currentMatchedPath)});
      }
      for (size_t idx : node->catchAllChild->exactLayers) {
        results.push_back(
            {idx, buildParams(), std::string(currentMatchedPath)});
      }
    }
    return;
  }

  std::string_view seg = segments[segIdx];

  if (node->children.find(std::string(seg)) != node->children.end()) {
    findMatches(node->children[std::string(seg)].get(), segments, segIdx + 1,
                currentParams, fullPath, results);
  }

  for (auto &[pname, child] : node->paramChildren) {
    currentParams.push_back({pname, seg});
    findMatches(child.get(), segments, segIdx + 1, currentParams, fullPath,
                results);
    currentParams.pop_back();
  }

  if (node->catchAllChild) {
    std::string_view restOfPath = fullPath.substr(currentMatchedPath.length());
    for (size_t idx : node->catchAllChild->prefixLayers) {
      results.push_back(
          {idx, buildParams(),
           std::string(currentMatchedPath) + std::string(restOfPath)});
    }
    for (size_t idx : node->catchAllChild->exactLayers) {
      results.push_back(
          {idx, buildParams(),
           std::string(currentMatchedPath) + std::string(restOfPath)});
    }
  }
}

Router::Router(const RouterOptions &options) : opts(options) {
  radixRoot = std::make_unique<RadixNode>();
}

Router::~Router() = default;

Router &Router::param(std::string_view name, ParamCallback fn) {
  params[std::string(name)].push_back(fn);
  return *this;
}

struct RouterDispatchState {
  size_t matchIdx = 0;
  std::vector<MatchResult> matchedLayers;
  std::string removed;
  bool slashAdded = false;
  std::string parentUrl;
  Request *req;
  Response *res;
  NextFunction done;
  Router *router;
};

void Router::handle(Request &req, Response &res, NextFunction callback) {
  auto state = std::make_shared<RouterDispatchState>();
  state->req = &req;
  state->res = &res;
  state->done = callback;
  state->router = this;
  state->parentUrl = req.baseUrl;

  if (req.originalUrl.empty()) {
    req.originalUrl = req.url;
  }

  std::string path = req.url;
  size_t qmark = path.find('?');
  if (qmark != std::string::npos)
    path = path.substr(0, qmark);

  if (path.empty())
    path = "/";

  std::vector<std::string_view> reqSegments = splitPathView(path);
  std::vector<std::pair<std::string_view, std::string_view>> initParams;
  findMatches(radixRoot.get(), reqSegments, 0, initParams, path,
              state->matchedLayers);

  std::sort(state->matchedLayers.begin(), state->matchedLayers.end(),
            [](const MatchResult &a, const MatchResult &b) {
              return a.layerIndex < b.layerIndex;
            });

  auto last =
      std::unique(state->matchedLayers.begin(), state->matchedLayers.end(),
                  [](const MatchResult &a, const MatchResult &b) {
                    return a.layerIndex == b.layerIndex;
                  });
  state->matchedLayers.erase(last, state->matchedLayers.end());

  auto nextFnPtr = std::make_shared<NextFunction>();
  auto loopActive = std::make_shared<bool>(false);

  auto nextCalled = std::make_shared<bool>(false);
  auto nextErr = std::make_shared<std::string>("");
  auto executeLoop = std::make_shared<std::function<void()>>();
  auto weakExecuteLoop = std::weak_ptr<std::function<void()>>(executeLoop);
  auto weakNextFn = std::weak_ptr<NextFunction>(nextFnPtr);

  *nextFnPtr = [state, loopActive, nextCalled, nextErr,
                weakExecuteLoop](const std::string &err) {
    *nextErr = err;
    *nextCalled = true;
    if (!*loopActive) {
      if (auto exec = weakExecuteLoop.lock()) {
        (*exec)();
      }
    }
  };

  *executeLoop = [state, loopActive, nextCalled, nextErr, weakNextFn,
                  weakExecuteLoop]() {
    *loopActive = true;

    while (*nextCalled) {
      *nextCalled = false;
      std::string err = *nextErr;

      if (state->res->finished) {
        *loopActive = false;
        return;
      }

      std::string layerError = (err == "route") ? "" : err;

      if (state->slashAdded) {
        state->req->url = state->req->url.substr(1);
        state->slashAdded = false;
      }

      if (!state->removed.empty()) {
        state->req->baseUrl = state->parentUrl;
        state->req->url = state->removed + state->req->url;
        state->removed = "";
      }

      if (layerError == "router" ||
          state->matchIdx >= state->matchedLayers.size()) {
        if (state->done)
          state->done(layerError == "router" ? "" : layerError);
        *loopActive = false;
        return;
      }

      Layer *layer = nullptr;
      bool match = false;
      Route *route = nullptr;
      MatchResult matchInfo;

      while (!match && state->matchIdx < state->matchedLayers.size()) {
        matchInfo = state->matchedLayers[state->matchIdx++];
        layer = state->router->stack[matchInfo.layerIndex].get();
        match = true;
        route = layer->route.get();

        if (!route) {
          continue;
        }

        if (!layerError.empty()) {
          match = false;
          route = nullptr;
          continue;
        }

        if (!route->_handlesMethod(state->req->method) &&
            state->req->method != "OPTIONS" && state->req->method != "HEAD") {
          match = false;
          route = nullptr;
        }
      }

      if (!match) {
        if (state->done)
          state->done(layerError);
        *loopActive = false;
        return;
      }

      if (route)
        state->req->route = route;

      layer->params = matchInfo.params;
      for (const auto &kv : matchInfo.params) {
        state->req->params[kv.first] = kv.second;
      }

      std::string layerPath = matchInfo.matchedPath;

      auto nextFn = weakNextFn.lock();
      if (!nextFn) {
        *loopActive = false;
        return;
      }

      auto trimPrefix = [state, layer, layerError, layerPath, nextFn]() {
        const std::string &path = state->req->url;
        if (layerPath != "" && layerPath != "/") {
          if (path.substr(0, layerPath.length()) != layerPath) {
            (*nextFn)(layerError);
            return;
          }

          if (path.length() > layerPath.length() &&
              path[layerPath.length()] != '/') {
            (*nextFn)(layerError);
            return;
          }

          state->removed = layerPath;
          state->req->url = state->req->url.substr(state->removed.length());

          if (state->req->url.empty() || state->req->url[0] != '/') {
            state->req->url = "/" + state->req->url;
            state->slashAdded = true;
          }

          std::string baseUrlAdd = state->removed;
          if (!baseUrlAdd.empty() && baseUrlAdd.back() == '/') {
            baseUrlAdd.pop_back();
          }
          state->req->baseUrl = state->parentUrl + baseUrlAdd;
        }

        if (!layerError.empty()) {
          layer->handleError(layerError, *(state->req), *(state->res), *nextFn);
        } else {
          layer->handleRequest(*(state->req), *(state->res), *nextFn);
        }
      };

      state->router->processParams(
          layer, *(state->req), *(state->res),
          [layerError, route, layer, trimPrefix, state,
           nextFn](const std::string &err) {
            if (!err.empty()) {
              (*nextFn)(layerError.empty() ? err : layerError);
            } else if (route) {
              layer->handleRequest(*(state->req), *(state->res), *nextFn);
            } else {
              trimPrefix();
            }
          });
    }

    *loopActive = false;
  };

  (*nextFnPtr)("");
}

struct ParamState {
  size_t keyIdx = 0;
  size_t cbIdx = 0;
  std::string key;
  std::string val;
};

void Router::processParams(Layer *layer, Request &req, Response &res,
                           NextFunction done) {
  if (layer->keys.empty()) {
    done("");
    return;
  }

  auto state = std::make_shared<ParamState>();
  Request *reqPtr = &req;
  Response *resPtr = &res;

  auto nextParam = std::make_shared<NextFunction>();
  auto nextCb = std::make_shared<NextFunction>();
  auto weakNextParam = std::weak_ptr<NextFunction>(nextParam);
  auto weakNextCb = std::weak_ptr<NextFunction>(nextCb);

  *nextParam = [this, layer, reqPtr, resPtr, state, weakNextParam, weakNextCb,
                done](const std::string &err) {
    if (!err.empty()) {
      done(err);
      return;
    }
    if (state->keyIdx >= layer->keys.size()) {
      done("");
      return;
    }

    state->cbIdx = 0;
    state->key = layer->keys[state->keyIdx++];
    state->val = reqPtr->params[state->key];

    if (this->params.find(state->key) == this->params.end() ||
        this->params.at(state->key).empty()) {
      auto np = weakNextParam.lock();
      if (np)
        (*np)("");
      return;
    }

    auto cb = weakNextCb.lock();
    if (cb)
      (*cb)("");
  };

  *nextCb = [this, layer, reqPtr, resPtr, state, weakNextParam,
             weakNextCb](const std::string &err) {
    if (!err.empty()) {
      auto np = weakNextParam.lock();
      if (np)
        (*np)(err);
      return;
    }

    auto &cbs = this->params.at(state->key);
    if (state->cbIdx >= cbs.size()) {
      auto np = weakNextParam.lock();
      if (np)
        (*np)("");
      return;
    }

    auto fn = cbs[state->cbIdx++];
    try {
      auto cb = weakNextCb.lock();
      if (cb)
        fn(*reqPtr, *resPtr, *cb, state->val, state->key);
    } catch (const std::exception &e) {
      auto cb = weakNextCb.lock();
      if (cb)
        (*cb)(e.what());
    }
  };

  (*nextParam)("");
}

Router &Router::use(const std::string &path, Middleware fn) {
  LayerOptions opts;
  opts.sensitive = this->opts.caseSensitive;
  opts.strict = false;
  opts.end = false;

  auto layer = std::make_unique<Layer>(path, opts, fn);
  this->stack.push_back(std::move(layer));
  insertIntoRadix(radixRoot.get(), path, false, this->stack.size() - 1);
  return *this;
}

Router &Router::use(const std::string &path, std::shared_ptr<Router> router) {
  Middleware fn = [router](Request &req, Response &res, NextFunction next) {
    router->handle(req, res, next);
  };
  return use(path, fn);
}

Router &Router::use(const std::string &path, ErrorMiddleware fn) {
  LayerOptions opts;
  opts.sensitive = this->opts.caseSensitive;
  opts.strict = false;
  opts.end = false;

  auto layer = std::make_unique<Layer>(path, opts, fn);
  this->stack.push_back(std::move(layer));
  insertIntoRadix(radixRoot.get(), path, false, this->stack.size() - 1);
  return *this;
}

Route *Router::route(const std::string &path) {
  auto r = std::make_unique<Route>(path);
  Route *r_ptr = r.get();

  LayerOptions opts;
  opts.sensitive = this->opts.caseSensitive;
  opts.strict = this->opts.strict;
  opts.end = true;

  auto layer = std::make_unique<Layer>(
      path, opts, [r_ptr](Request &req, Response &res, NextFunction next) {
        r_ptr->dispatch(req, res, next);
      });

  layer->route = std::move(r);
  this->stack.push_back(std::move(layer));
  insertIntoRadix(radixRoot.get(), path, true, this->stack.size() - 1);
  return r_ptr;
}

Router &Router::all(const std::string &path, Middleware fn) {
  route(path)->all(fn);
  return *this;
}

Router &Router::get(const std::string &path, Middleware fn) {
  route(path)->get(fn);
  return *this;
}

Router &Router::post(const std::string &path, Middleware fn) {
  route(path)->post(fn);
  return *this;
}

Router &Router::put(const std::string &path, Middleware fn) {
  route(path)->put(fn);
  return *this;
}

Router &Router::del(const std::string &path, Middleware fn) {
  route(path)->del(fn);
  return *this;
}

} // namespace express
