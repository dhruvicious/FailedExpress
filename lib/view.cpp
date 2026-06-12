#include "view.hpp"
#include <filesystem>

namespace express {
namespace fs = std::filesystem;

View::View(const std::string &name, const ViewOptions &options)
    : name(name), defaultEngine(options.defaultEngine), root(options.root) {
  fs::path p(name);
  ext = p.extension().string();

  if (ext.empty() && defaultEngine.empty()) {
    throw std::runtime_error(
        "No default engine was specified and no extension was provided.");
  }

  std::string fileName = name;

  if (ext.empty()) {
    ext = (defaultEngine[0] != '.') ? "." + defaultEngine : defaultEngine;
    fileName += ext;
  }

  if (!options.engines ||
      options.engines->find(ext) == options.engines->end()) {
    return;
  }

  engine = options.engines->at(ext);

  path = lookup(fileName);
}

std::string View::lookup(const std::string &lookupName) {
  std::string resolvedPath;

  for (const auto &r : root) {
    fs::path loc = fs::absolute(fs::path(r) / lookupName);
    std::string dir = loc.parent_path().string();
    std::string file = loc.filename().string();

    resolvedPath = resolve(dir, file);
    if (!resolvedPath.empty()) {
      break;
    }
  }

  return resolvedPath;
}

void View::render(const nlohmann::json &options, RenderCallback callback) {
  if (!engine) {
    std::string mod = ext.empty() ? "" : ext.substr(1);
    if (callback)
      callback("Module \"" + mod + "\" does not provide a view engine.", "");
    return;
  }
  engine(path, options, callback);
}

std::string View::resolve(const std::string &dir, const std::string &file) {
  fs::path targetPath = fs::path(dir) / file;

  if (tryStat(targetPath.string())) {
    return targetPath.string();
  }

  fs::path fileWithoutExt = fs::path(file).stem();
  fs::path indexPath = fs::path(dir) / fileWithoutExt / ("index" + ext);

  if (tryStat(indexPath.string())) {
    return indexPath.string();
  }

  return "";
}

bool View::tryStat(const std::string &statPath) {
  try {
    return fs::exists(statPath) && fs::is_regular_file(statPath);
  } catch (const fs::filesystem_error &e) {
    return false;
  }
}

} // namespace express
