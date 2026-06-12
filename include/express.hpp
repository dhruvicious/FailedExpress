#pragma once
#include "application.hpp"

namespace express {

std::shared_ptr<Application> express();

std::shared_ptr<Router>
createRouter(const RouterOptions &options = RouterOptions());

extern Middleware json();
extern Middleware raw();
extern Middleware text();
extern Middleware urlencoded();
extern Middleware serveStatic(const std::string &root);

} // namespace express
