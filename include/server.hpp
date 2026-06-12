#pragma once

#include <App.h>
#include <csignal>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

#include "application.hpp"
#include "file_sender.hpp"

namespace {
inline us_listen_socket_t *g_shutdownSocket = nullptr;
inline uWS::Loop *g_shutdownLoop = nullptr;
inline volatile std::sig_atomic_t g_shutdownRequested = 0;

inline void signalHandler(int) {
  if (g_shutdownRequested)
    return;
  g_shutdownRequested = 1;

  if (g_shutdownSocket && g_shutdownLoop) {
    us_listen_socket_t *sock = g_shutdownSocket;
    g_shutdownSocket = nullptr;
    g_shutdownLoop->defer([sock]() {
      if (sock)
        us_listen_socket_close(0, sock);
    });
  }
}
} // namespace

namespace express {

template <bool SSL>
void attachHandlers(Application *self, uWS::TemplatedApp<SSL> &app,
                    uWS::Loop *mainLoop) {
  app.any("/*", [self, mainLoop](uWS::HttpResponse<SSL> *res,
                                 uWS::HttpRequest *req) {
    size_t maxPayload = 10 * 1024 * 1024;
    if (self->settings.contains("max payload") &&
        self->settings["max payload"].is_number())
      maxPayload = self->settings["max payload"].get<size_t>();

    auto clStr = req->getHeader("content-length");
    if (!clStr.empty()) {
      try {
        if (std::stoull(std::string(clStr)) > maxPayload) {
          res->writeStatus("413 Payload Too Large")->end("Payload Too Large");
          return;
        }
      } catch (...) {
      }
    }

    auto exReq = std::make_shared<express::Request>();
    exReq->method = std::string(req->getMethod());
    std::transform(exReq->method.begin(), exReq->method.end(),
                   exReq->method.begin(), ::toupper);
    exReq->url = std::string(req->getUrl());
    exReq->originalUrl = exReq->url;

    int headerCount = 0;
    for (auto p : *req) {
      if (++headerCount > 100)
        break;
      std::string k(p.first);
      std::transform(k.begin(), k.end(), k.begin(), ::tolower);
      k.erase(std::remove(k.begin(), k.end(), '\r'), k.end());
      k.erase(std::remove(k.begin(), k.end(), '\n'), k.end());
      exReq->headers[k] = std::string(p.second);
    }

    auto mainThreadId = std::this_thread::get_id();
    auto buffer = std::make_shared<std::string>();
    auto isAborted = std::make_shared<std::atomic<bool>>(false);
    res->onAborted([isAborted]() { *isAborted = true; });

    res->onData([self, res, exReq, buffer, isAborted, mainThreadId,
                 mainLoop](std::string_view chunk, bool isLast) mutable {
      if (*isAborted)
        return;

      size_t maxPayload = 10 * 1024 * 1024;
      if (self->settings.contains("max payload") &&
          self->settings["max payload"].is_number())
        maxPayload = self->settings["max payload"].get<size_t>();

      if (buffer->size() + chunk.size() > maxPayload) {
        if (std::this_thread::get_id() == mainThreadId) {
          res->writeStatus("413 Payload Too Large")->end("Payload Too Large");
        } else {
          uWS::Loop::get()->defer([res]() {
            res->writeStatus("413 Payload Too Large")->end("Payload Too Large");
          });
        }
        *isAborted = true;
        return;
      }

      buffer->append(chunk.data(), chunk.size());

      if (!isLast)
        return;

      exReq->body = *buffer;
      buffer->clear();
      buffer->shrink_to_fit();

      auto exRes = std::make_shared<express::Response>();
      exReq->app = self;
      exRes->app = self;

      auto hasResponded = std::make_shared<std::atomic<bool>>(false);

      exRes->_writeStatus = [res, isAborted, hasResponded, mainThreadId,
                             mainLoop](const std::string &s) {
        if (hasResponded->load(std::memory_order_acquire) || *isAborted)
          return;
        if (std::this_thread::get_id() == mainThreadId) {
          res->writeStatus(s);
        } else {
          mainLoop->defer([res, isAborted, s]() {
            if (!*isAborted)
              res->writeStatus(s);
          });
        }
      };

      exRes->_writeHeader = [res, isAborted, hasResponded, mainThreadId,
                             mainLoop](const std::string &k,
                                       const std::string &v) {
        if (hasResponded->load(std::memory_order_acquire) || *isAborted)
          return;
        if (std::this_thread::get_id() == mainThreadId) {
          res->writeHeader(k, v);
        } else {
          mainLoop->defer([res, isAborted, k, v]() {
            if (!*isAborted)
              res->writeHeader(k, v);
          });
        }
      };

      exRes->_sendData = [res, isAborted, hasResponded, mainThreadId,
                          mainLoop](const std::string &d) {
        if (hasResponded->load(std::memory_order_acquire) || *isAborted)
          return;
        hasResponded->store(true, std::memory_order_release);
        if (std::this_thread::get_id() == mainThreadId) {
          res->end(d);
        } else {
          mainLoop->defer([res, isAborted, d]() {
            if (!*isAborted)
              res->end(d);
          });
        }
      };

      std::weak_ptr<express::Response> weakExRes = exRes;
      exRes->_streamFile = [self, res, exReq, weakExRes, isAborted,
                            hasResponded](const std::string &path) {
        if (hasResponded->load(std::memory_order_acquire) || *isAborted)
          return;
        hasResponded->store(true, std::memory_order_release);
        auto exRes = weakExRes.lock();
        if (!exRes)
          return;
        auto ml = uWS::Loop::get();
        sendFile<SSL>(ml, res, exReq, exRes, isAborted, self->threadPool.get(),
                      path);
      };

      bool handled = false;
      self->handle(*exReq, *exRes,
                   [&handled, exRes, exReq](const std::string &err) {
                     handled = true;
                     if (!err.empty())
                       exRes->status(500).send("Internal Server Error: " + err);
                     else
                       exRes->status(404).send("Cannot " + exReq->method + " " +
                                               exReq->url);
                   });
    });
  });
}

inline void startServer(Application *app, int port,
                        std::function<void()> callback) {
  uWS::Loop *mainLoop = uWS::Loop::get();
  auto uwsApp = new uWS::App();
  attachHandlers<false>(app, *uwsApp, mainLoop);
  uwsApp
      ->listen(port,
               [port, callback, mainLoop](auto *socket) {
                 if (socket) {
                   std::cout << "ExpressCpp server listening on port " << port
                             << std::endl;
                   g_shutdownSocket = (us_listen_socket_t *)socket;
                   g_shutdownLoop = mainLoop;
                   g_shutdownRequested = 0;
                   std::signal(SIGINT, signalHandler);
                   std::signal(SIGTERM, signalHandler);
                   if (callback)
                     callback();
                 } else {
                   std::cerr << "Failed to listen on port " << port
                             << std::endl;
                 }
               })
      .run();
  delete uwsApp;
}

inline void startServerSSL(Application *app, int port,
                           const Application::SSLOptions &ssl,
                           std::function<void()> callback) {
  uWS::Loop *mainLoop = uWS::Loop::get();

  uWS::SocketContextOptions opts{};
  opts.cert_file_name = ssl.certFile.empty() ? nullptr : ssl.certFile.c_str();
  opts.key_file_name = ssl.keyFile.empty() ? nullptr : ssl.keyFile.c_str();
  opts.ca_file_name = ssl.caFile.empty() ? nullptr : ssl.caFile.c_str();
  opts.passphrase = ssl.passphrase.empty() ? nullptr : ssl.passphrase.c_str();
  opts.dh_params_file_name =
      ssl.dhParamsFile.empty() ? nullptr : ssl.dhParamsFile.c_str();

  auto uwsApp = new uWS::SSLApp(opts);
  attachHandlers<true>(app, *uwsApp, mainLoop);
  uwsApp
      ->listen(port,
               [port, callback, mainLoop](auto *socket) {
                 if (socket) {
                   std::cout << "ExpressCpp TLS server listening on port "
                             << port << std::endl;
                   g_shutdownSocket = (us_listen_socket_t *)socket;
                   g_shutdownLoop = mainLoop;
                   g_shutdownRequested = 0;
                   std::signal(SIGINT, signalHandler);
                   std::signal(SIGTERM, signalHandler);
                   if (callback)
                     callback();
                 } else {
                   std::cerr << "Failed to listen on TLS port " << port
                             << " — check cert/key paths and permissions"
                             << std::endl;
                 }
               })
      .run();
  delete uwsApp;
}

} // namespace express
