#include "application.hpp"
#include "server.hpp"

namespace express {

Application::Application() {
  queryParserFn = utils::compileQueryParser("simple");
  trustProxyFn = utils::compileTrust(false);
  threadPool = std::make_unique<ThreadPool>();
  defaultConfiguration();
}

Application::~Application() = default;

void Application::defaultConfiguration() {
  std::string env = "development";
  if (const char *e = std::getenv("NODE_ENV"))
    env = e;

  enable("x-powered-by");
  set("etag", "weak");
  set("env", env);
  set("query parser", "simple");
  set("subdomain offset", 2);
  set("trust proxy", false);
  set("views", "views");
  set("jsonp callback name", "callback");

  mountpath = "/";
  locals["settings"] = settings;

  if (env == "production")
    enable("view cache");
}

Application &Application::set(const std::string &setting,
                              const nlohmann::json &val) {
  settings[setting] = val;

  if (setting == "etag") {
    if (val.is_boolean())
      etagFn = utils::compileETag(val.get<bool>());
    else if (val.is_string())
      etagFn = utils::compileETag(val.get<std::string>());
  } else if (setting == "query parser") {
    if (val.is_boolean())
      queryParserFn = utils::compileQueryParser(val.get<bool>());
    else if (val.is_string())
      queryParserFn = utils::compileQueryParser(val.get<std::string>());
  } else if (setting == "trust proxy") {
    if (val.is_boolean())
      trustProxyFn = utils::compileTrust(val.get<bool>());
    else if (val.is_number_integer())
      trustProxyFn = utils::compileTrust(val.get<int>());
    else if (val.is_string())
      trustProxyFn = utils::compileTrust(val.get<std::string>());
  }

  return *this;
}

nlohmann::json Application::get(const std::string &setting) const {
  auto it = settings.find(setting);
  return (it != settings.end()) ? it.value() : nlohmann::json{};
}

Application &Application::enable(const std::string &s) { return set(s, true); }
Application &Application::disable(const std::string &s) {
  return set(s, false);
}

bool Application::enabled(const std::string &s) const {
  auto v = get(s);
  return v.is_boolean() && v.get<bool>();
}
bool Application::disabled(const std::string &s) const { return !enabled(s); }

Application &Application::engine(const std::string &ext, EngineFunction fn) {
  std::string e = ext;
  if (!e.empty() && e[0] != '.')
    e = "." + e;
  engines[e] = fn;
  return *this;
}

Router &Application::lazyRouter() {
  if (!_router)
    _router = std::make_unique<Router>();
  return *_router;
}

Application &Application::use(const std::string &path, Middleware fn) {
  lazyRouter().use(path, fn);
  return *this;
}
Application &Application::use(const std::string &path, ErrorMiddleware fn) {
  lazyRouter().use(path, fn);
  return *this;
}
Application &Application::use(const std::string &path,
                              std::shared_ptr<Application> app) {
  lazyRouter();
  app->mountpath = path;
  app->parent = this;
  subApps.push_back(app);
  _router->use(path, [app](Request &req, Response &res, NextFunction next) {
    app->handle(req, res, next);
  });
  return *this;
}
Application &Application::use(const std::string &path,
                              std::shared_ptr<Router> router) {
  lazyRouter();
  _router->use(path, router);
  return *this;
}

Application &Application::get(const std::string &path, Middleware fn) {
  lazyRouter().get(path, fn);
  return *this;
}
Application &Application::post(const std::string &path, Middleware fn) {
  lazyRouter().post(path, fn);
  return *this;
}
Application &Application::put(const std::string &path, Middleware fn) {
  lazyRouter().put(path, fn);
  return *this;
}
Application &Application::del(const std::string &path, Middleware fn) {
  lazyRouter().del(path, fn);
  return *this;
}
Application &Application::all(const std::string &path, Middleware fn) {
  lazyRouter().all(path, fn);
  return *this;
}

void Application::handle(Request &req, Response &res, NextFunction callback) {
  if (enabled("x-powered-by"))
    res.set("X-Powered-By", "ExpressCpp");

  req.res = &res;
  res.req = &req;

  req.trustProxyFn = trustProxyFn;
  req.queryParserFn = queryParserFn;
  if (settings.contains("subdomain offset"))
    req.subdomainOffset = settings["subdomain offset"].get<int>();

  res.etagFn = etagFn;
  if (settings.contains("secret"))
    res.secret = settings["secret"].get<std::string>();
  if (settings.contains("json spaces"))
    res.jsonSpaces = settings["json spaces"].get<int>();
  if (settings.contains("jsonp callback name"))
    res.jsonpCallbackName = settings["jsonp callback name"].get<std::string>();

  res.appRenderFn = [this](const std::string &view, const nlohmann::json &opts,
                           auto cb) { render(view, opts, cb); };

  if (!res.locals.is_object())
    res.locals = nlohmann::json::object();

  lazyRouter().handle(req, res, callback);
}

void Application::render(
    const std::string &name, const nlohmann::json &options,
    std::function<void(const std::string &, const std::string &)> callback) {

  bool cache = options.contains("cache") && options["cache"].is_boolean()
                   ? options["cache"].get<bool>()
                   : enabled("view cache");

  if (cache) {
    std::lock_guard<std::mutex> lock(viewCacheMutex);
    auto it = viewCache.find(name);
    if (it != viewCache.end()) {
      it->second.render(options, callback);
      return;
    }
  }

  ViewOptions viewOpts;
  viewOpts.defaultEngine = settings.contains("view engine")
                               ? settings["view engine"].get<std::string>()
                               : "";

  if (settings.contains("views")) {
    auto v = settings["views"];
    if (v.is_string())
      viewOpts.root.push_back(v.get<std::string>());
    else if (v.is_array())
      for (auto &e : v)
        viewOpts.root.push_back(e.get<std::string>());
  } else {
    viewOpts.root.push_back("views");
  }
  viewOpts.engines = &engines;

  View newView(name, viewOpts);
  if (newView.getPath().empty()) {
    if (callback)
      callback("Failed to lookup view \"" + name + "\"", "");
    return;
  }

  if (cache) {
    std::lock_guard<std::mutex> lock(viewCacheMutex);
    auto [it, inserted] = viewCache.insert({name, newView});
    it->second.render(options, callback);
  } else {
    newView.render(options, callback);
  }
}

void Application::listen(int port, std::function<void()> callback) {
  startServer(this, port, callback);
}

void Application::listenSSL(int port, const SSLOptions &ssl,
                            std::function<void()> callback) {
  startServerSSL(this, port, ssl, callback);
}

} // namespace express
