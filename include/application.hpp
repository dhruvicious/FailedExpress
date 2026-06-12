#pragma once
#include <string>
#include <unordered_map>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include "request.hpp"
#include "response.hpp"
#include "view.hpp"
#include "router.hpp"
#include "utils.hpp"
#include "utils/thread_pool.hpp"

namespace express {

using EngineFunction = EngineFunc;

class Application {
public:
    Application();
    ~Application();

    nlohmann::json settings = nlohmann::json::object();
    nlohmann::json locals = nlohmann::json::object();
    std::unordered_map<std::string, EngineFunction> engines;
    std::unordered_map<std::string, View> viewCache;
    
    std::string mountpath = "/";
    Application* parent = nullptr;
    std::vector<std::shared_ptr<Application>> subApps;
    std::unique_ptr<ThreadPool> threadPool;

    utils::ETagFunction etagFn = utils::wetag;
    utils::QueryParserFunction queryParserFn;
    utils::TrustFunction trustProxyFn;

    Application& set(const std::string& setting, const nlohmann::json& val);
    nlohmann::json get(const std::string& setting) const;
    Application& enable(const std::string& setting);
    Application& disable(const std::string& setting);
    bool enabled(const std::string& setting) const;
    bool disabled(const std::string& setting) const;

    Application& engine(const std::string& ext, EngineFunction fn);

    Application& use(const std::string& path, Middleware fn);
    Application& use(Middleware fn) { return use("/", fn); }
    Application& use(const std::string& path, ErrorMiddleware fn);
    Application& use(ErrorMiddleware fn) { return use("/", fn); }
    Application& use(const std::string& path, std::shared_ptr<Application> app);

    Application& use(const std::string& path, std::shared_ptr<Router> router);
    Application& use(std::shared_ptr<Router> router) { return use("/", router); }

    Application& get(const std::string& path, Middleware fn);
    Application& post(const std::string& path, Middleware fn);
    Application& put(const std::string& path, Middleware fn);
    Application& del(const std::string& path, Middleware fn); 
    Application& all(const std::string& path, Middleware fn);

    void handle(Request& req, Response& res, NextFunction callback);
    void render(const std::string& name, const nlohmann::json& options, std::function<void(const std::string& err, const std::string& html)> callback);

    void listen(int port, std::function<void()> callback = nullptr);

    struct SSLOptions {
        std::string certFile;
        std::string keyFile;
        std::string caFile;
        std::string passphrase;
        std::string dhParamsFile;
    };

    void listenSSL(int port, const SSLOptions& ssl,
                   std::function<void()> callback = nullptr);

private:
    std::mutex viewCacheMutex;
    std::unique_ptr<Router> _router;
    Router& lazyRouter();
    void defaultConfiguration();
};

}
