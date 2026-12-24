// A small JSON reader, enough for GitHub's releases answer.
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace b3 {
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    const Json* get(const std::string& key) const;   // object member or nullptr
    std::string str(const std::string& key) const;   // member as string ("" if missing)
    double num(const std::string& key) const;
    bool boolean(const std::string& key) const;
};
// Returns false on malformed input. Depth-limited.
bool parse_json(const std::string& text, Json* out);
}  // namespace b3
