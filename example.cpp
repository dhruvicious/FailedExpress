#include "express.hpp"
#include "utils/template_engine.hpp"
#include <iostream>

int main() {
  auto app = express::express();

  app->engine("html", express::injaEngine());
  app->set("view engine", "html");
  app->set("views", "../views");

  app->use([](express::Request &req, express::Response &res,
              express::NextFunction next) {
    std::cout << "[LOG] Incoming request: " << req.method << " " << req.url
              << std::endl;
    next("");
    std::cout << "[LOG] Outgoing response: " << req.method << " " << req.url
              << " " << res.statusCode << std::endl;
  });
  app->use(express::json());
  app->use(express::urlencoded());

  app->use(express::serveStatic("../public"));

  app->post("/echo", [](express::Request &req, express::Response &res,
                        express::NextFunction next) {
    res.set("Content-Type", "application/json");
    res.send(req.bodyJson.is_null() ? "{}" : req.bodyJson.dump());
  });

  app->get("/welcome", [](express::Request &req, express::Response &res,
                         express::NextFunction next) {
    res.send("Welcome to expressCpp!\n\nThis framework is powered by "
             "uWebSockets and C++17.");
  });

  app->get("/users/:id", [](express::Request &req, express::Response &res,
                            express::NextFunction next) {
    res.send("You requested user ID: " + req.params["id"]);
  });

  app->get("/api/data", [](express::Request &req, express::Response &res,
                           express::NextFunction next) {
    res.set("Content-Type", "application/json");
    res.send("{\"status\": \"success\", \"message\": \"ExpressCpp is running "
             "fast!\"}");
  });

  app->get("/download", [](express::Request &req, express::Response &res,
                           express::NextFunction next) {
    res.download("./test_download.txt", "secret_payload.txt");
  });

  auto apiRouter = express::createRouter();
  apiRouter->get("/users", [](express::Request &req, express::Response &res,
                              express::NextFunction next) {
    nlohmann::json users = {{"users", {"Alice", "Bob", "Charlie"}}};
    res.json(users);
  });
  apiRouter->post("/users", [](express::Request &req, express::Response &res,
                               express::NextFunction next) {
    res.status(201).send("User created");
  });
  app->use("/api/v1", apiRouter);

  app->get("/view/dashboard", [](express::Request &req, express::Response &res,
                                 express::NextFunction next) {
    res.render(
        "index",
        {{"title", "ExpressCpp Dashboard"},
         {"name", "Developer"},
         {"tagline", "A blazing-fast Express-like framework in C++17, powered "
                     "by uWebSockets."},
         {"engine_version", "3.4.0"},
         {"badges",
          nlohmann::json::array({{{"key", "Language"}, {"value", "C++17"}},
                                 {{"key", "Server"}, {"value", "uWebSockets"}},
                                 {{"key", "Templates"}, {"value", "Inja v3"}},
                                 {{"key", "JSON"}, {"value", "nlohmann"}}})},
         {"stats", nlohmann::json::array(
                       {{{"value", "<1ms"}, {"label", "Avg Response Time"}},
                        {{"value", "10k+"}, {"label", "Req/sec (uWS)"}},
                        {{"value", "C++17"}, {"label", "Standard"}}})},
         {"features",
          nlohmann::json::array(
              {{{"icon", "⚡"},
                {"name", "uWebSockets"},
                {"desc", "One of the fastest HTTP servers available, built on "
                         "epoll/kqueue."},
                {"new", false}},
               {{"icon", "🗂️"},
                {"name", "Inja Templates"},
                {"desc", "Jinja2-style server-side rendering with loops, "
                         "conditionals, and partials."},
                {"new", true}},
               {{"icon", "🔀"},
                {"name", "Radix Routing"},
                {"desc", "Fast param extraction, nested routers, and "
                         "middleware stacks."},
                {"new", false}},
               {{"icon", "📦"},
                {"name", "Body Parsing"},
                {"desc",
                 "JSON, urlencoded, raw, and text body parsers built in."},
                {"new", false}},
               {{"icon", "🗃️"},
                {"name", "Static Files"},
                {"desc", "File serving with Range support, ETag, security path "
                         "guards."},
                {"new", false}},
               {{"icon", "🧩"},
                {"name", "Modular Routers"},
                {"desc",
                 "Express-style createRouter() with mountable sub-apps."},
                {"new", false}}})}});
  });

  app->get("/view/profile", [](express::Request &req, express::Response &res,
                               express::NextFunction next) {
    res.render("profile",
               {{"user",
                 {{"name", "Bedhruvicious"},
                  {"initials", "B"},
                  {"role", "Lead Engineer"},
                  {"email", "dev@expresscpp.io"},
                  {"joined", "June 2025"},
                  {"location", "India 🇮🇳"},
                  {"posts", 42},
                  {"is_admin", true},
                  {"bio", "Building expressCpp — a high-performance C++17 web "
                          "framework inspired by Express.js."},
                  {"skills", nlohmann::json::array(
                                 {"C++17", "uWebSockets", "CMake", "REST APIs",
                                  "Template Engines", "Linux"})}}}});
  });

  app->get("/view/table", [](express::Request &req, express::Response &res,
                             express::NextFunction next) {
    res.render("table",
               {{"title", "User Directory"},
                {"count", 5},
                {"rows", nlohmann::json::array({{{"name", "Alice Chen"},
                                                 {"email", "alice@example.com"},
                                                 {"role", "Admin"},
                                                 {"status", "active"},
                                                 {"joined", "Jan 2024"}},
                                                {{"name", "Bob Martinez"},
                                                 {"email", "bob@example.com"},
                                                 {"role", "Developer"},
                                                 {"status", "active"},
                                                 {"joined", "Mar 2024"}},
                                                {{"name", "Carol White"},
                                                 {"email", "carol@example.com"},
                                                 {"role", "Designer"},
                                                 {"status", "pending"},
                                                 {"joined", "Apr 2024"}},
                                                {{"name", "Dave Kim"},
                                                 {"email", "dave@example.com"},
                                                 {"role", "DevOps"},
                                                 {"status", "active"},
                                                 {"joined", "May 2024"}},
                                                {{"name", "Eve Johnson"},
                                                 {"email", "eve@example.com"},
                                                 {"role", "QA"},
                                                 {"status", "inactive"},
                                                 {"joined", "Jun 2024"}}})}});
  });

  app->listen(8080, []() {
    std::cout << "Server is up and running on http://localhost:8080"
              << std::endl;
  });

  return 0;
}
