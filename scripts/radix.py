import sys

cpp_code = """
#include "router.hpp"
#include <algorithm>
#include <iostream>

namespace express {

struct Router::RadixNode {
    std::unordered_map<std::string, std::unique_ptr<RadixNode>> children;
    std::unique_ptr<RadixNode> paramChild;
    std::unique_ptr<RadixNode> catchAllChild;

    std::string paramName;

    std::vector<size_t> exactLayers;
    std::vector<size_t> prefixLayers;
};

static std::vector<std::string> splitPath(const std::string& path) {
    std::vector<std::string> segments;
    size_t start = 0;
    while (start < path.length()) {
        if (path[start] == '/') { start++; continue; }
        size_t end = path.find('/', start);
        if (end == std::string::npos) end = path.length();
        segments.push_back(path.substr(start, end - start));
        start = end;
    }
    return segments;
}

static void insertIntoRadix(Router::RadixNode* root, const std::string& pattern, bool isEnd, size_t layerIdx) {
    if (pattern == "*" || pattern == "" || pattern == "/") {
        if (isEnd && pattern != "/") {
             root->exactLayers.push_back(layerIdx);
        } else {
             root->prefixLayers.push_back(layerIdx);
        }
        return;
    }

    auto segments = splitPath(pattern);
    Router::RadixNode* curr = root;

    for (const auto& seg : segments) {
        if (seg[0] == ':') {
            if (!curr->paramChild) {
                curr->paramChild = std::make_unique<Router::RadixNode>();
                std::string pname = seg.substr(1);
                size_t p = pname.find('(');
                if (p != std::string::npos) pname = pname.substr(0, p);
                curr->paramChild->paramName = pname;
            }
            curr = curr->paramChild.get();
        } else if (seg == "*") {
            if (!curr->catchAllChild) curr->catchAllChild = std::make_unique<Router::RadixNode>();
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

struct MatchResult {
    size_t layerIndex;
    std::unordered_map<std::string, std::string> params;
    std::string matchedPath;
};

static void findMatches(Router::RadixNode* node, const std::vector<std::string>& segments, size_t segIdx,
                 std::unordered_map<std::string, std::string>& currentParams,
                 std::string currentMatchedPath,
                 std::vector<MatchResult>& results) {
    if (!node) return;

    for (size_t idx : node->prefixLayers) {
        results.push_back({idx, currentParams, currentMatchedPath});
    }

    if (segIdx == segments.size()) {
        for (size_t idx : node->exactLayers) {
            results.push_back({idx, currentParams, currentMatchedPath});
        }
        if (node->catchAllChild) {
            for (size_t idx : node->catchAllChild->prefixLayers) {
                results.push_back({idx, currentParams, currentMatchedPath});
            }
            for (size_t idx : node->catchAllChild->exactLayers) {
                results.push_back({idx, currentParams, currentMatchedPath});
            }
        }
        return;
    }

    const std::string& seg = segments[segIdx];
    std::string nextMatchedPath = currentMatchedPath + (currentMatchedPath == "/" ? "" : "/") + seg;

    if (node->children.find(seg) != node->children.end()) {
        findMatches(node->children[seg].get(), segments, segIdx + 1, currentParams, nextMatchedPath, results);
    }

    if (node->paramChild) {
        currentParams[node->paramChild->paramName] = seg;
        findMatches(node->paramChild.get(), segments, segIdx + 1, currentParams, nextMatchedPath, results);
        currentParams.erase(node->paramChild->paramName);
    }

    if (node->catchAllChild) {
        std::string restOfPath = currentMatchedPath;
        for (size_t i = segIdx; i < segments.size(); ++i) {
            restOfPath += (restOfPath == "/" ? "" : "/") + segments[i];
        }
        for (size_t idx : node->catchAllChild->prefixLayers) {
            results.push_back({idx, currentParams, restOfPath});
        }
        for (size_t idx : node->catchAllChild->exactLayers) {
            results.push_back({idx, currentParams, restOfPath});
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
  if (qmark != std::string::npos) path = path.substr(0, qmark);

  std::vector<std::string> reqSegments = splitPath(path);
  std::unordered_map<std::string, std::string> initParams;
  findMatches(radixRoot.get(), reqSegments, 0, initParams, "/", state->matchedLayers);

  std::sort(state->matchedLayers.begin(), state->matchedLayers.end(), [](const MatchResult& a, const MatchResult& b) {
      return a.layerIndex < b.layerIndex;
  });

  auto last = std::unique(state->matchedLayers.begin(), state->matchedLayers.end(), [](const MatchResult& a, const MatchResult& b) {
      return a.layerIndex == b.layerIndex;
  });
  state->matchedLayers.erase(last, state->matchedLayers.end());

  auto nextFnPtr = std::make_shared<NextFunction>();
  *nextFnPtr = [state, nextFnPtr](const std::string &err) {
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

    if (layerError == "router" || state->matchIdx >= state->matchedLayers.size()) {
      if (state->done)
        state->done(layerError == "router" ? "" : layerError);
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
        // ordinary middleware
        continue;
      }

      if (!layerError.empty()) {
        match = false;
        continue;
      }

      if (!route->_handlesMethod(state->req->method) &&
          state->req->method != "OPTIONS" && state->req->method != "HEAD") {
        match = false;
      }
    }

    if (!match) {
      if (state->done)
        state->done(layerError);
      return;
    }

    if (route)
      state->req->route = route;

    // Capture params using RadixTree match
    layer->params = matchInfo.params; // Update layer for processParams compatibility
    for (const auto &kv : matchInfo.params) {
      state->req->params[kv.first] = kv.second;
    }

    std::string layerPath = matchInfo.matchedPath;

    auto trimPrefix = [state, layer, layerError, layerPath, nextFnPtr, path = state->req->url]() {
      if (layerPath != "" && layerPath != "/") {
        if (path.substr(0, layerPath.length()) != layerPath) {
          (*nextFnPtr)(layerError);
          return;
        }

        if (path.length() > layerPath.length() &&
            path[layerPath.length()] != '/') {
          (*nextFnPtr)(layerError);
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
        layer->handleError(layerError, *(state->req), *(state->res),
                           *nextFnPtr);
      } else {
        layer->handleRequest(*(state->req), *(state->res), *nextFnPtr);
      }
    };

    state->router->processParams(
        layer, *(state->req), *(state->res),
        [layerError, route, layer, trimPrefix, state,
         nextFnPtr](const std::string &err) {
          if (!err.empty()) {
            (*nextFnPtr)(layerError.empty() ? err : layerError);
          } else if (route) {
            layer->handleRequest(*(state->req), *(state->res), *nextFnPtr);
          } else {
            trimPrefix();
          }
        });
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

  auto nextParam = std::make_shared<NextFunction>();
  auto nextCb = std::make_shared<NextFunction>();

  *nextParam = [this, layer, &req, &res, state, nextParam, nextCb,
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
    state->val = req.params[state->key];

    if (this->params.find(state->key) == this->params.end() ||
        this->params.at(state->key).empty()) {
      (*nextParam)("");
      return;
    }

    (*nextCb)("");
  };

  *nextCb = [this, layer, &req, &res, state, nextParam,
             nextCb](const std::string &err) {
    if (!err.empty()) {
      (*nextParam)(err);
      return;
    }

    auto &cbs = this->params.at(state->key);
    if (state->cbIdx >= cbs.size()) {
      (*nextParam)("");
      return;
    }

    auto fn = cbs[state->cbIdx++];
    try {
      fn(req, res, *nextCb, state->val, state->key);
    } catch (const std::exception &e) {
      (*nextCb)(e.what());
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

  auto layer = std::make_unique<Layer>(path, opts,
                           [r_ptr](Request &req, Response &res, NextFunction next) {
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
"""

with open("/Users/bedhruvicious/Desktop/Projects/expressCpp/lib/router.cpp", "w") as f:
    f.write(cpp_code)
