#pragma once

#include <inja/inja.hpp>
#include <nlohmann/json.hpp>
#include <filesystem>
#include <string>

#include "view.hpp"

namespace express {

inline EngineFunc injaEngine() {
    return [](const std::string &path,
              const nlohmann::json &options,
              RenderCallback callback) {
        try {
            std::string templateDir =
                std::filesystem::path(path).parent_path().string() + "/";

            inja::Environment env(templateDir);

            nlohmann::json data = nlohmann::json::object();

            if (options.contains("_locals") && options["_locals"].is_object()) {
                for (auto &[k, v] : options["_locals"].items())
                    data[k] = v;
            }

            for (auto &[k, v] : options.items()) {
                if (k == "_locals") continue;
                data[k] = v;
            }

            std::string filename = std::filesystem::path(path).filename().string();
            std::string result   = env.render_file(filename, data);

            if (callback) callback("", result);
        } catch (const std::exception &e) {
            if (callback) callback(e.what(), "");
        }
    };
}

}
