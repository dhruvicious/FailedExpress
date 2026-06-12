#pragma once

#include <atomic>
#include <memory>
#include <string>

#include "HttpResponse.h"
#include "request.hpp"
#include "response.hpp"
#include "utils/thread_pool.hpp"

namespace uWS {
class Loop;
}

namespace express {

template <bool SSL>
void sendFile(uWS::Loop *mainLoop, uWS::HttpResponse<SSL> *res,
              const std::shared_ptr<express::Request> &exReq,
              const std::shared_ptr<express::Response> &exRes,
              const std::shared_ptr<std::atomic<bool>> &isAborted,
              ThreadPool *threadPool, const std::string &path);

}

#include "file_sender.tpp"
