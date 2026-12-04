#include "lichess_json.hpp"

#include <cmath>
#include <cstdlib>

namespace lichess {
namespace {

class Parser {
public:
    explicit Parser(const std::string& input) : input_(input) {}

    bool parse(JsonValue& output, std::string& error) {
        skipWhitespace();
        if (!parseValue(output, 0)) {
            error = error_.empty() ? "Invalid JSON data." : error_;
            return false;
        }
        skipWhitespace();
        if (offset_ != input_.size()) {
            error = "Unexpected data after JSON value.";
            return false;
        }
        return true;
    }

private:
    void skipWhitespace() {
        while (offset_ < input_.size() &&
               (input_[offset_] == ' ' || input_[offset_] == '\t' ||
                input_[offset_] == '\r' || input_[offset_] == '\n')) {
            ++offset_;
        }
    }

    bool parseValue(JsonValue& value, unsigned depth) {
        if (depth > 64 || offset_ >= input_.size()) return fail("Invalid JSON value.");
        const char current = input_[offset_];
        if (current == '"') {
            value.type = JsonValue::Type::String;
            return parseString(value.string);
        }
        if (current == '{') return parseObject(value, depth + 1);
        if (current == '[') return parseArray(value, depth + 1);
        if (current == 't' && consumeLiteral("true")) {
            value.type = JsonValue::Type::Boolean;
            value.boolean = true;
            return true;
        }
        if (current == 'f' && consumeLiteral("false")) {
            value.type = JsonValue::Type::Boolean;
            value.boolean = false;
            return true;
        }
        if (current == 'n' && consumeLiteral("null")) return true;
        if (current == '-' || (current >= '0' && current <= '9')) {
            return parseNumber(value);
        }
        return fail("Unexpected character in JSON value.");
    }

    bool parseObject(JsonValue& value, unsigned depth) {
        value.type = JsonValue::Type::Object;
        ++offset_;
        skipWhitespace();
        if (consume('}')) return true;
        while (offset_ < input_.size()) {
            std::string key;
            if (!parseString(key)) return false;
            skipWhitespace();
            if (!consume(':')) return fail("Expected ':' in JSON object.");
            skipWhitespace();
            JsonValue child;
            if (!parseValue(child, depth)) return false;
            if (!value.object.emplace(std::move(key), std::move(child)).second) {
                return fail("Duplicate key in JSON object.");
            }
            skipWhitespace();
            if (consume('}')) return true;
            if (!consume(',')) return fail("Expected ',' in JSON object.");
            skipWhitespace();
        }
        return fail("Unterminated JSON object.");
    }

    bool parseArray(JsonValue& value, unsigned depth) {
        value.type = JsonValue::Type::Array;
        ++offset_;
        skipWhitespace();
        if (consume(']')) return true;
        while (offset_ < input_.size()) {
            JsonValue child;
            if (!parseValue(child, depth)) return false;
            value.array.push_back(std::move(child));
            skipWhitespace();
            if (consume(']')) return true;
            if (!consume(',')) return fail("Expected ',' in JSON array.");
            skipWhitespace();
        }
        return fail("Unterminated JSON array.");
    }

    bool parseString(std::string& output) {
        if (!consume('"')) return fail("Expected JSON string.");
        while (offset_ < input_.size()) {
            const unsigned char value =
                static_cast<unsigned char>(input_[offset_++]);
            if (value == '"') return true;
            if (value < 0x20) return fail("Control character in JSON string.");
            if (value != '\\') {
                output.push_back(static_cast<char>(value));
                continue;
            }
            if (offset_ >= input_.size()) return fail("Incomplete JSON escape.");
            const char escaped = input_[offset_++];
            switch (escaped) {
                case '"': output.push_back('"'); break;
                case '\\': output.push_back('\\'); break;
                case '/': output.push_back('/'); break;
                case 'b': output.push_back('\b'); break;
                case 'f': output.push_back('\f'); break;
                case 'n': output.push_back('\n'); break;
                case 'r': output.push_back('\r'); break;
                case 't': output.push_back('\t'); break;
                case 'u': {
                    unsigned codepoint = 0;
                    if (!parseHexCodepoint(codepoint)) return false;
                    if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                        if (offset_ + 2 > input_.size() ||
                            input_[offset_] != '\\' ||
                            input_[offset_ + 1] != 'u') {
                            return fail("Invalid JSON surrogate pair.");
                        }
                        offset_ += 2;
                        unsigned low = 0;
                        if (!parseHexCodepoint(low) ||
                            low < 0xDC00 || low > 0xDFFF) {
                            return fail("Invalid JSON surrogate pair.");
                        }
                        codepoint = 0x10000 + ((codepoint - 0xD800) << 10) +
                                    (low - 0xDC00);
                    } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
                        return fail("Unexpected low JSON surrogate.");
                    }
                    appendUtf8(output, codepoint);
                    break;
                }
                default: return fail("Invalid JSON escape.");
            }
        }
        return fail("Unterminated JSON string.");
    }

    bool parseHexCodepoint(unsigned& value) {
        if (offset_ + 4 > input_.size()) return fail("Incomplete JSON unicode escape.");
        value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const char digit = input_[offset_++];
            value <<= 4;
            if (digit >= '0' && digit <= '9') value |= digit - '0';
            else if (digit >= 'a' && digit <= 'f') value |= digit - 'a' + 10;
            else if (digit >= 'A' && digit <= 'F') value |= digit - 'A' + 10;
            else return fail("Invalid JSON unicode escape.");
        }
        return true;
    }

    static void appendUtf8(std::string& output, unsigned value) {
        if (value <= 0x7F) {
            output.push_back(static_cast<char>(value));
        } else if (value <= 0x7FF) {
            output.push_back(static_cast<char>(0xC0 | (value >> 6)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
        } else if (value <= 0xFFFF) {
            output.push_back(static_cast<char>(0xE0 | (value >> 12)));
            output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
        } else {
            output.push_back(static_cast<char>(0xF0 | (value >> 18)));
            output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3F)));
        }
    }

    bool parseNumber(JsonValue& value) {
        const std::size_t start = offset_;
        if (consume('-') && offset_ >= input_.size()) {
            return fail("Incomplete JSON number.");
        }
        if (consume('0')) {
            if (offset_ < input_.size() && input_[offset_] >= '0' &&
                input_[offset_] <= '9') {
                return fail("Leading zero in JSON number.");
            }
        } else {
            if (!consumeDigits()) return fail("Invalid JSON number.");
        }
        if (consume('.')) {
            if (!consumeDigits()) return fail("Invalid JSON fraction.");
        }
        if (consume('e') || consume('E')) {
            if (!consume('+')) consume('-');
            if (!consumeDigits()) return fail("Invalid JSON exponent.");
        }
        const std::string token = input_.substr(start, offset_ - start);
        char* end = nullptr;
        value.number = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || !std::isfinite(value.number)) {
            return fail("Invalid JSON number.");
        }
        value.type = JsonValue::Type::Number;
        return true;
    }

    bool consumeDigits() {
        const std::size_t start = offset_;
        while (offset_ < input_.size() && input_[offset_] >= '0' &&
               input_[offset_] <= '9') {
            ++offset_;
        }
        return offset_ != start;
    }

    bool consume(char expected) {
        if (offset_ < input_.size() && input_[offset_] == expected) {
            ++offset_;
            return true;
        }
        return false;
    }

    bool consumeLiteral(const char* literal) {
        const std::string expected(literal);
        if (input_.compare(offset_, expected.size(), expected) != 0) return false;
        offset_ += expected.size();
        return true;
    }

    bool fail(const char* message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    const std::string& input_;
    std::size_t offset_ = 0;
    std::string error_;
};

}  // namespace

const JsonValue* JsonValue::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &found->second;
}

std::string JsonValue::stringOr(const std::string& fallback) const {
    return type == Type::String ? string : fallback;
}

bool JsonValue::boolOr(bool fallback) const {
    return type == Type::Boolean ? boolean : fallback;
}

int JsonValue::intOr(int fallback) const {
    if (type != Type::Number || number < -2147483648.0 ||
        number > 2147483647.0) {
        return fallback;
    }
    return static_cast<int>(number);
}

bool parseJson(const std::string& input, JsonValue& output,
               std::string& error) {
    output = JsonValue{};
    error.clear();
    if (input.size() > 2 * 1024 * 1024) {
        error = "JSON response exceeds the 2 MiB limit.";
        return false;
    }
    return Parser(input).parse(output, error);
}

}  // namespace lichess
