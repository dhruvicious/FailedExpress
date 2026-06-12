#pragma once

#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace express {

using RenderCallback =
    std::function<void(const std::string &err, const std::string &html)>;

using EngineFunc =
    std::function<void(const std::string &path, const nlohmann::json &options,
                       RenderCallback callback)>;

struct ViewOptions {
  std::string defaultEngine;
  std::vector<std::string> root;
  std::unordered_map<std::string, EngineFunc> *engines = nullptr;
};

class View {
private:
  std::string defaultEngine;
  std::string ext;
  std::string name;
  std::vector<std::string> root;
  std::string path;
  EngineFunc engine;

  std::string lookup(const std::string &name);
  std::string resolve(const std::string &dir, const std::string &file);
  bool tryStat(const std::string &path);

public:
  View(const std::string &name, const ViewOptions &options);

  void render(const nlohmann::json &options, RenderCallback callback);

  std::string getPath() const { return path; }
  std::string getExt() const { return ext; }
};
} // namespace express
