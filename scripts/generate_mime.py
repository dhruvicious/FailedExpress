import urllib.request
import os

URL = "https://raw.githubusercontent.com/apache/httpd/trunk/docs/conf/mime.types"
HPP_OUTPUT = "src/utils/mime.hpp"
CPP_OUTPUT = "src/utils/mime.cpp"

def generate():
    print(f"Downloading MIME types from {URL}...")
    req = urllib.request.Request(URL, headers={'User-Agent': 'Mozilla/5.0'})
    with urllib.request.urlopen(req) as response:
        content = response.read().decode('utf-8')

    lines = content.split('\n')

    # Map of extension -> mimetype
    mime_map = {}

    for line in lines:
        line = line.strip()
        if not line or line.startswith('#'):
            continue

        parts = line.split()
        if len(parts) < 2:
            continue

        mimetype = parts[0]
        extensions = parts[1:]

        for ext in extensions:
            mime_map[ext] = mimetype

    print(f"Parsed {len(mime_map)} extensions.")

    # Write HPP
    hpp_content = """#pragma once
#include <string>

namespace express {
namespace utils {

    std::string mimeLookup(const std::string& ext);

} // namespace utils
} // namespace express
"""
    with open(HPP_OUTPUT, 'w') as f:
        f.write(hpp_content)

    # Write CPP
    cpp_content = """#include "mime.hpp"
#include <unordered_map>

namespace express {
namespace utils {

    static const std::unordered_map<std::string, std::string> mimeTypesDb = {
"""
    # Write entries
    entries = []
    for ext, mime in sorted(mime_map.items()):
        entries.append(f'        {{"{ext}", "{mime}"}}')

    cpp_content += ",\n".join(entries)
    cpp_content += """
    };

    std::string mimeLookup(const std::string& ext) {
        auto it = mimeTypesDb.find(ext);
        if (it != mimeTypesDb.end()) {
            return it->second;
        }
        return "application/octet-stream";
    }

} // namespace utils
} // namespace express
"""
    with open(CPP_OUTPUT, 'w') as f:
        f.write(cpp_content)

    print("Successfully generated src/utils/mime.hpp and src/utils/mime.cpp")

if __name__ == "__main__":
    generate()
