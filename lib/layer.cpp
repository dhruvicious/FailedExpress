#include "layer.hpp"
#include "route.hpp"

namespace express {

Layer::Layer(const std::string &p, const LayerOptions &options, Middleware fn)
    : handleFn(fn), isErrorHandler(false), pathPattern(p), opts(options) {
  compilePath(p);
}

Layer::Layer(const std::string &p, const LayerOptions &options,
             ErrorMiddleware fn)
    : errorHandleFn(fn), isErrorHandler(true), pathPattern(p), opts(options) {
  compilePath(p);
}

Layer::~Layer() = default;

void Layer::compilePath(const std::string &p) {
  if (p == "*" || p == "") {
    fastStar = true;
  } else if (p == "/" && !opts.end) {
    fastSlash = true;
    slash = true;
  } else {
    std::string pattern = "^";
    std::string paramName;
    bool inParam = false;

    for (size_t i = 0; i < p.length(); ++i) {
      char c = p[i];
      if (c == ':') {
        inParam = true;
        paramName = "";
      } else if (inParam) {
        if (std::isalnum(c) || c == '_') {
          paramName += c;
        } else {
          keys.push_back(paramName);
          pattern += "([^/]+)";
          inParam = false;
          pattern += c;
        }
      } else {
        if (c == '.' || c == '-' || c == '+' || c == '?' || c == '(' ||
            c == ')' || c == '^' || c == '$') {
          pattern += "\\";
        }
        pattern += c;
      }
    }
    if (inParam) {
      keys.push_back(paramName);
      pattern += "([^/]+)";
    }

    if (!opts.strict) {
      pattern += "/?";
    }

    if (opts.end) {
      pattern += "$";
    } else {
      pattern += "(?:/.*)?$";
    }

    auto regexFlags = opts.sensitive
                          ? std::regex::ECMAScript
                          : std::regex::ECMAScript | std::regex::icase;
    regex = std::regex(pattern, regexFlags);
  }
}

bool Layer::match(const std::string &reqPath) {
  if (fastStar) {
    params.clear();
    path = reqPath;
    return true;
  }
  if (fastSlash) {
    params.clear();
    path = "";
    return true;
  }

  std::smatch matchResults;
  if (std::regex_match(reqPath, matchResults, regex)) {
    params.clear();
    for (size_t i = 0; i < keys.size(); ++i) {
      if (i + 1 < matchResults.size()) {
        params[keys[i]] = matchResults[i + 1].str();
      }
    }
    path = matchResults[0].str();
    return true;
  }

  return false;
}

void Layer::handleRequest(Request &req, Response &res, NextFunction next) {
  if (isErrorHandler) {
    next("");
    return;
  }

  try {
    if (handleFn)
      handleFn(req, res, next);
    else
      next("");
  } catch (const std::exception &e) {
    next(e.what());
  }
}

void Layer::handleError(const std::string &error, Request &req, Response &res,
                        NextFunction next) {
  if (!isErrorHandler) {
    next(error);
    return;
  }

  try {
    if (errorHandleFn)
      errorHandleFn(error, req, res, next);
    else
      next(error);
  } catch (const std::exception &e) {
    next(e.what());
  }
}

} // namespace express
