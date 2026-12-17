#pragma once

#include <string>
#include <utility>
#include <vector>

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;

    const Json* find(const std::string& key) const;
    std::string text(const std::string& key, const std::string& fallback = {}) const;
    int integer(const std::string& key, int fallback) const;
    bool flag(const std::string& key, bool fallback) const;
};

Json parseJson(const std::string& text);
std::string escapeJson(const std::string& value);
std::string jsonScalar(const Json& value);
