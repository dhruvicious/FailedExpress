#pragma once

#include <algorithm>
#include <atomic>
#include <ctime>
#include <fstream>
#include <string>
#include <memory>
#include <sys/stat.h>
#include <iostream>

#include <App.h>
#include "utils.hpp"
#include "utils/thread_pool.hpp"

namespace express {

static constexpr int kMaxConcurrentReads = 16;
inline std::atomic<int> g_activeReads{0};

static constexpr std::streamsize kStreamChunkSize = 512 * 1024;

static inline std::string makeETag(off_t size, time_t mtime) {
  return "\"" + std::to_string(size) + "-" + std::to_string(mtime) + "\"";
}

static inline std::string httpDate(time_t t) {
  char buf[64];
  struct tm tm_info;
  gmtime_r(&t, &tm_info);
  strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", &tm_info);
  return buf;
}

struct FileStreamState {
  std::string path;
  std::ifstream file;
  std::streamsize start;
  std::streamsize end;
  std::streamsize totalSize;
  std::streamsize currentOffset;
  std::streamsize endOffset;
  std::shared_ptr<std::atomic<bool>> isAborted;
  uWS::Loop *mainLoop;
  ThreadPool *threadPool;

  FileStreamState(const std::string &path, std::streamsize start, std::streamsize end, std::streamsize totalSize,
                  const std::shared_ptr<std::atomic<bool>> &isAborted, uWS::Loop *mainLoop, ThreadPool *threadPool)
      : path(path), start(start), end(end), totalSize(totalSize), currentOffset(start), endOffset(end),
        isAborted(isAborted), mainLoop(mainLoop), threadPool(threadPool) {
    file.open(path, std::ios::binary);
  }
};

template <bool SSL>
void streamNextChunk(const std::shared_ptr<FileStreamState> &state, uWS::HttpResponse<SSL> *res) {
  if (*(state->isAborted)) return;

  if (state->currentOffset > state->endOffset) {
    return;
  }

  std::streamsize remaining = state->endOffset - state->currentOffset + 1;
  std::streamsize chunkSize = std::min<std::streamsize>(remaining, kStreamChunkSize);

  int prev = g_activeReads.fetch_add(1, std::memory_order_relaxed);
  if (prev >= kMaxConcurrentReads) {
    g_activeReads.fetch_sub(1, std::memory_order_relaxed);
    state->mainLoop->defer([res, state]() {
      if (!*(state->isAborted))
        res->writeStatus("503 Service Unavailable")->end("Server Too Busy");
    });
    return;
  }

  state->threadPool->enqueue([state, res, chunkSize]() {
    struct ReadGuard {
      ~ReadGuard() { g_activeReads.fetch_sub(1, std::memory_order_relaxed); }
    } guard;

    if (*(state->isAborted)) return;

    auto data = std::make_shared<std::string>(chunkSize, '\0');
    if (state->file.is_open()) {
      state->file.seekg(state->currentOffset, std::ios::beg);
      state->file.read(data->data(), chunkSize);
      data->resize(state->file.gcount());
    }

    state->mainLoop->defer([state, res, data]() {
      if (*(state->isAborted)) return;

      std::streamsize bytesRead = data->size();
      if (bytesRead == 0) {
        res->close();
        return;
      }

      state->currentOffset += bytesRead;
      std::streamsize totalResponseSize = state->endOffset - state->start + 1;

      auto [ok, hasResponded] = res->tryEnd(*data, totalResponseSize);

      if (hasResponded) {
        return;
      }

      if (ok) {
        streamNextChunk<SSL>(state, res);
      } else {
        res->onWritable([state, res](int offset) {
          if (*(state->isAborted)) return false;
          streamNextChunk<SSL>(state, res);
          return false;
        });
      }
    });
  });
}

template <bool SSL>
void sendFile(uWS::Loop                               *mainLoop,
               uWS::HttpResponse<SSL>                  *res,
               const std::shared_ptr<express::Request>  &exReq,
               const std::shared_ptr<express::Response> &exRes,
               const std::shared_ptr<std::atomic<bool>> &isAborted,
               ThreadPool                              *threadPool,
               const std::string                       &path) {

  struct stat fileStat;
  if (stat(path.c_str(), &fileStat) != 0) {
    mainLoop->defer([res, isAborted]() {
      if (!*isAborted)
        res->writeStatus("404 Not Found")->end("File Not Found");
    });
    return;
  }

  std::string etag         = makeETag(fileStat.st_size, fileStat.st_mtime);
  std::string lastModified = httpDate(fileStat.st_mtime);

  std::string ifNoneMatch = exReq->get("if-none-match");
  std::string ifModifiedSince = exReq->get("if-modified-since");

  std::string cleanIfNoneMatch = ifNoneMatch;
  if (cleanIfNoneMatch.rfind("W/", 0) == 0) {
    cleanIfNoneMatch = cleanIfNoneMatch.substr(2);
  }
  std::string cleanETag = etag;
  if (cleanETag.rfind("W/", 0) == 0) {
    cleanETag = cleanETag.substr(2);
  }

  bool isUnmodified = false;
  if (!cleanIfNoneMatch.empty() && cleanIfNoneMatch == cleanETag) {
    isUnmodified = true;
  } else if (ifNoneMatch.empty() && !ifModifiedSince.empty() && ifModifiedSince == lastModified) {
    isUnmodified = true;
  }

  if (isUnmodified) {
    mainLoop->defer([res, isAborted, etag, lastModified]() {
      if (*isAborted) return;
      res->cork([res, etag, lastModified]() {
        res->writeStatus("304 Not Modified");
        res->writeHeader("ETag",          etag);
        res->writeHeader("Last-Modified", lastModified);
        res->writeHeader("Cache-Control", "public, max-age=86400");
        res->writeHeader("Accept-Ranges", "bytes");
        res->end();
      });
    });
    return;
  }

  std::streamsize totalSize = fileStat.st_size;
  std::streamsize start     = 0;
  std::streamsize end       = totalSize > 0 ? totalSize - 1 : 0;
  bool            isRange   = false;

  std::string rangeHeader = exReq->get("range");
  if (!rangeHeader.empty() && rangeHeader.find("bytes=") == 0) {
    std::string range = rangeHeader.substr(6);
    size_t      dash  = range.find('-');
    if (dash != std::string::npos) {
      try {
        std::string startStr = range.substr(0, dash);
        std::string endStr   = range.substr(dash + 1);
        if (startStr.empty() && !endStr.empty()) {
          std::streamsize len = std::stoll(endStr);
          start = len > totalSize ? 0 : totalSize - len;
          end = totalSize - 1;
        } else {
          if (!startStr.empty()) start = std::stoll(startStr);
          if (!endStr.empty())   end   = std::stoll(endStr);
        }
        if (end >= totalSize)  end   = totalSize > 0 ? totalSize - 1 : 0;
        isRange = true;
      } catch (...) {}
    }
  }

  std::string ifRange = exReq->get("if-range");
  if (isRange && !ifRange.empty()) {
    std::string cleanIfRange = ifRange;
    if (cleanIfRange.rfind("W/", 0) == 0) {
      cleanIfRange = cleanIfRange.substr(2);
    }
    std::string cleanETag = etag;
    if (cleanETag.rfind("W/", 0) == 0) {
      cleanETag = cleanETag.substr(2);
    }
    if (cleanIfRange != cleanETag && ifRange != lastModified) {
      isRange = false;
      start   = 0;
      end     = totalSize > 0 ? totalSize - 1 : 0;
    }
  }

  if (totalSize > 0 && (start > end || start >= totalSize)) {
    mainLoop->defer([res, isAborted, totalSize]() {
      if (*isAborted) return;
      res->cork([res, totalSize]() {
        res->writeStatus("416 Range Not Satisfiable");
        res->writeHeader("Content-Range", "bytes */" + std::to_string(totalSize));
        res->end();
      });
    });
    return;
  }

  auto state = std::make_shared<FileStreamState>(path, start, end, totalSize, isAborted, mainLoop, threadPool);
  std::streamsize totalResponseSize = end - start + 1;
  std::streamsize firstChunkSize = std::min<std::streamsize>(totalResponseSize, kStreamChunkSize);

  int prev = g_activeReads.fetch_add(1, std::memory_order_relaxed);
  if (prev >= kMaxConcurrentReads) {
    g_activeReads.fetch_sub(1, std::memory_order_relaxed);
    mainLoop->defer([res, isAborted]() {
      if (!*isAborted)
        res->writeStatus("503 Service Unavailable")->end("Server Too Busy");
    });
    return;
  }

  if (!threadPool->enqueue([state, res, firstChunkSize, exRes, etag, lastModified, isRange, totalResponseSize]() {
        struct ReadGuard {
          ~ReadGuard() { g_activeReads.fetch_sub(1, std::memory_order_relaxed); }
        } guard;

        if (*(state->isAborted)) return;

        auto data = std::make_shared<std::string>(firstChunkSize, '\0');
        if (state->file.is_open()) {
          state->file.seekg(state->start, std::ios::beg);
          state->file.read(data->data(), firstChunkSize);
          data->resize(state->file.gcount());
        }

        state->mainLoop->defer([state, res, data, exRes, etag, lastModified, isRange, totalResponseSize]() {
          if (*(state->isAborted)) return;

          std::streamsize bytesRead = data->size();
          if (bytesRead == 0) {
            res->close();
            return;
          }

          state->currentOffset += bytesRead;

          res->cork([res, state, data, exRes, etag, lastModified, isRange, totalResponseSize]() {
            if (isRange) {
              res->writeStatus("206 Partial Content");
              res->writeHeader("Content-Range",
                               "bytes " + std::to_string(state->start) +
                               "-"      + std::to_string(state->end)   +
                               "/"      + std::to_string(state->totalSize));
            } else {
              res->writeStatus("200 OK");
            }

            for (const auto &kv : exRes->headers) {
              std::string name  = kv.first;
              std::string lower = name;
              std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
              if (lower == "content-length"  ||
                  lower == "content-range"   ||
                  lower == "accept-ranges"   ||
                  lower == "etag"            ||
                  lower == "last-modified"   ||
                  lower == "cache-control")
                continue;
              for (const auto &val : kv.second)
                res->writeHeader(name, val);
            }

            res->writeHeader("Accept-Ranges",  "bytes");
            res->writeHeader("ETag",           etag);
            res->writeHeader("Last-Modified",  lastModified);
            res->writeHeader("Cache-Control",  "public, max-age=86400");

            auto [ok, hasResponded] = res->tryEnd(*data, totalResponseSize);

            if (hasResponded) {
              return;
            }

            if (ok) {
              streamNextChunk<SSL>(state, res);
            } else {
              res->onWritable([state, res](int offset) {
                if (*(state->isAborted)) return false;
                streamNextChunk<SSL>(state, res);
                return false;
              });
            }
          });
        });
      })) {
    g_activeReads.fetch_sub(1, std::memory_order_relaxed);
    mainLoop->defer([res, isAborted]() {
      if (!*isAborted)
        res->writeStatus("503 Service Unavailable")->end("Server Too Busy");
    });
  }
}

}
