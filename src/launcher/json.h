#pragma once
// A small JSON reader for the mod manager's files (mod.json, the catalogue): enough of the format for them,
// with limits on nesting and size instead of speed.

#include <string>
#include <utility>
#include <vector>

namespace swrots::launcher {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string; // UTF-8
    std::vector<Json> array;
    std::vector<std::pair<std::string, Json>> object;

    // A member of an object; null when missing or when this is not an object.
    const Json* Find(const char* key) const;
    // Members by type, with a default when missing or of another type.
    std::string Text(const char* key, const std::string& fallback = {}) const;
    double Number(const char* key, double fallback = 0.0) const;
    bool Bool(const char* key, bool fallback = false) const;
};

// Reads `text` (UTF-8, a byte order mark allowed). False with `error` set when it is not valid JSON.
bool ParseJson(const std::string& text, Json& out, std::string& error);
// `text` as a JSON string, quotes included.
std::string JsonQuote(const std::string& text);

} // namespace swrots::launcher
