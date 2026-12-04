#pragma once

#include <map>
#include <string>
#include <vector>

namespace lichess {

struct JsonValue {
    enum class Type { Null, Boolean, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;

    const JsonValue* find(const std::string& key) const;
    std::string stringOr(const std::string& fallback = {}) const;
    bool boolOr(bool fallback = false) const;
    int intOr(int fallback = 0) const;
};

bool parseJson(const std::string& input, JsonValue& output,
               std::string& error);

}  // namespace lichess
