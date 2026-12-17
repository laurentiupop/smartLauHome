#include "json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

const Json* Json::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& field : o) {
        if (field.first == key) return &field.second;
    }
    return nullptr;
}

std::string Json::text(const std::string& key, const std::string& fallback) const {
    const Json* field = find(key);
    if (!field) return fallback;
    if (field->type == Type::String) return field->s;
    if (field->type == Type::Bool || field->type == Type::Number) return jsonScalar(*field);
    return fallback;
}

int Json::integer(const std::string& key, int fallback) const {
    const Json* field = find(key);
    if (!field || field->type != Type::Number) return fallback;
    return static_cast<int>(field->n);
}

bool Json::flag(const std::string& key, bool fallback) const {
    const Json* field = find(key);
    if (!field || field->type != Type::Bool) return fallback;
    return field->b;
}

std::string escapeJson(const std::string& value) {
    std::string out;
    out.reserve(value.size());
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string jsonScalar(const Json& value) {
    if (value.type == Json::Type::String) return value.s;
    if (value.type == Json::Type::Bool) return value.b ? "true" : "false";
    if (value.type == Json::Type::Number) {
        if (std::isfinite(value.n) && std::floor(value.n) == value.n && std::abs(value.n) < 1e15) {
            return std::to_string(static_cast<long long>(value.n));
        }
        return std::to_string(value.n);
    }
    return {};
}

namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : in_(text) {}

    Json parseValue() {
        const char c = peek();
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') return parseString();
        if (c == 't' || c == 'f') return parseBool();
        if (c == 'n') return parseNull();
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber();
        throw std::runtime_error("invalid json");
    }

    void finish() {
        skip();
        if (i_ != in_.size()) throw std::runtime_error("trailing data in json");
    }

private:
    const std::string& in_;
    size_t i_ = 0;

    void skip() {
        while (i_ < in_.size() && std::isspace(static_cast<unsigned char>(in_[i_]))) ++i_;
    }

    char peek() {
        skip();
        if (i_ >= in_.size()) throw std::runtime_error("unexpected end of json");
        return in_[i_];
    }

    char take() {
        const char c = peek();
        ++i_;
        return c;
    }

    bool consume(char expected) {
        if (peek() != expected) return false;
        ++i_;
        return true;
    }

    Json parseObject() {
        if (take() != '{') throw std::runtime_error("expected object");
        Json json;
        json.type = Json::Type::Object;
        if (consume('}')) return json;
        while (true) {
            Json key = parseString();
            if (take() != ':') throw std::runtime_error("expected colon");
            json.o.emplace_back(key.s, parseValue());
            if (consume('}')) break;
            if (take() != ',') throw std::runtime_error("expected comma");
        }
        return json;
    }

    Json parseArray() {
        if (take() != '[') throw std::runtime_error("expected array");
        Json json;
        json.type = Json::Type::Array;
        if (consume(']')) return json;
        while (true) {
            json.a.push_back(parseValue());
            if (consume(']')) break;
            if (take() != ',') throw std::runtime_error("expected comma");
        }
        return json;
    }

    Json parseString() {
        if (take() != '"') throw std::runtime_error("expected string");
        std::string value;
        while (i_ < in_.size()) {
            const char c = in_[i_++];
            if (c == '"') {
                Json json;
                json.type = Json::Type::String;
                json.s = std::move(value);
                return json;
            }
            if (c == '\\') {
                if (i_ >= in_.size()) throw std::runtime_error("bad escape");
                const char escaped = in_[i_++];
                if (escaped == '"' || escaped == '\\' || escaped == '/') value.push_back(escaped);
                else if (escaped == 'n') value.push_back('\n');
                else if (escaped == 't') value.push_back('\t');
                else if (escaped == 'r') value.push_back('\r');
                else throw std::runtime_error("bad escape");
            } else {
                value.push_back(c);
            }
        }
        throw std::runtime_error("unterminated string");
    }

    Json parseBool() {
        skip();
        Json json;
        json.type = Json::Type::Bool;
        if (in_.compare(i_, 4, "true") == 0) {
            json.b = true;
            i_ += 4;
            return json;
        }
        if (in_.compare(i_, 5, "false") == 0) {
            json.b = false;
            i_ += 5;
            return json;
        }
        throw std::runtime_error("expected boolean");
    }

    Json parseNull() {
        skip();
        if (in_.compare(i_, 4, "null") != 0) throw std::runtime_error("expected null");
        i_ += 4;
        Json json;
        json.type = Json::Type::Null;
        return json;
    }

    Json parseNumber() {
        skip();
        const size_t start = i_;
        if (i_ < in_.size() && in_[i_] == '-') ++i_;
        const size_t digits = i_;
        while (i_ < in_.size() && std::isdigit(static_cast<unsigned char>(in_[i_]))) ++i_;
        if (i_ < in_.size() && in_[i_] == '.') {
            ++i_;
            while (i_ < in_.size() && std::isdigit(static_cast<unsigned char>(in_[i_]))) ++i_;
        }
        if (i_ == digits) throw std::runtime_error("expected number");
        char* end = nullptr;
        const double number = std::strtod(in_.c_str() + start, &end);
        if (end != in_.c_str() + i_) throw std::runtime_error("bad number");
        Json json;
        json.type = Json::Type::Number;
        json.n = number;
        return json;
    }
};

}  // namespace

Json parseJson(const std::string& text) {
    Parser parser(text);
    Json json = parser.parseValue();
    parser.finish();
    return json;
}
