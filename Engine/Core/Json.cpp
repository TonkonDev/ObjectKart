#include "Core/Json.h"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace ok {

namespace {

const Json& nullValue()
{
    static const Json nullJson;
    return nullJson;
}

} // namespace

bool Json::parse(const std::string& text, Json& out, std::string& error)
{
    class JsonParser {
    public:
        JsonParser(const std::string& src, Json& out, std::string& err)
            : src_(src), out_(out), error_(err) {}

        bool run()
        {
            skipWhitespace();
            if (!parseValue(out_)) return false;
            skipWhitespace();
            if (pos_ != src_.size()) {
                fail("unexpected trailing characters");
                return false;
            }
            return true;
        }

    private:
        const std::string& src_;
        Json& out_;
        std::string& error_;
        size_t pos_ = 0;

        bool fail(const std::string& message)
        {
            if (error_.empty()) {
                size_t line = 1;
                size_t col = 1;
                for (size_t i = 0; i < pos_ && i < src_.size(); ++i) {
                    if (src_[i] == '\n') {
                        ++line;
                        col = 1;
                    } else {
                        ++col;
                    }
                }
                std::ostringstream ss;
                ss << "line " << line << ", column " << col << ": " << message;
                error_ = ss.str();
            }
            return false;
        }

        void skipWhitespace()
        {
            while (pos_ < src_.size()) {
                const char c = src_[pos_];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    ++pos_;
                } else {
                    break;
                }
            }
        }

        bool consume(char expected)
        {
            if (pos_ < src_.size() && src_[pos_] == expected) {
                ++pos_;
                return true;
            }
            return false;
        }

        bool parseValue(Json& target)
        {
            skipWhitespace();
            if (pos_ >= src_.size()) return fail("unexpected end of input");

            const char c = src_[pos_];
            if (c == '{') return parseObject(target);
            if (c == '[') return parseArray(target);
            if (c == '"') return parseString(target);
            if (c == 't') return parseLiteral("true", target, true);
            if (c == 'f') return parseLiteral("false", target, false);
            if (c == 'n') return parseNull(target);
            if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(target);
            return fail("unexpected character in value");
        }

        bool parseLiteral(const char* text, Json& target, bool value)
        {
            const size_t len = std::char_traits<char>::length(text);
            for (size_t i = 0; i < len; ++i) {
                if (pos_ + i >= src_.size() || src_[pos_ + i] != text[i]) {
                    return fail("invalid literal");
                }
            }
            pos_ += len;
            target = Json();
            target.type_ = Json::Type::Bool;
            target.bool_ = value;
            return true;
        }

        bool parseNull(Json& target)
        {
            if (src_.compare(pos_, 4, "null") != 0) return fail("invalid literal, expected null");
            pos_ += 4;
            target = Json();
            return true;
        }

        bool parseNumber(Json& target)
        {
            const size_t start = pos_;
            if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
            if (pos_ < src_.size() && src_[pos_] == '.') {
                ++pos_;
                while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
            }
            if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
                ++pos_;
                if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
                while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
            }
            if (pos_ == start) return fail("invalid number");

            const std::string token = src_.substr(start, pos_ - start);
            char* end = nullptr;
            const double value = std::strtod(token.c_str(), &end);
            if (!end || *end != '\0' || !std::isfinite(value)) return fail("invalid number");

            target = Json();
            target.type_ = Json::Type::Number;
            target.number_ = value;
            return true;
        }

        bool parseStringValue(std::string& result)
        {
            if (!consume('"')) return fail("expected string");
            result.clear();
            while (pos_ < src_.size()) {
                const char c = src_[pos_++];
                if (c == '"') return true;
                if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
                if (c == '\\') {
                    if (pos_ >= src_.size()) return fail("unterminated escape sequence");
                    const char esc = src_[pos_++];
                    switch (esc) {
                    case '"': result.push_back('"'); break;
                    case '\\': result.push_back('\\'); break;
                    case '/': result.push_back('/'); break;
                    case 'b': result.push_back('\b'); break;
                    case 'f': result.push_back('\f'); break;
                    case 'n': result.push_back('\n'); break;
                    case 'r': result.push_back('\r'); break;
                    case 't': result.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return fail("truncated unicode escape");
                        unsigned int code = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = src_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
                            else return fail("invalid unicode escape");
                        }
                        // Minimal UTF-8 encoding; surrogate pairs are not needed by game content.
                        if (code < 0x80) {
                            result.push_back(static_cast<char>(code));
                        } else if (code < 0x800) {
                            result.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            result.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            result.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            result.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            result.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                        break;
                    }
                    default: return fail("invalid escape sequence");
                    }
                } else {
                    result.push_back(c);
                }
            }
            return fail("unterminated string");
        }

        bool parseString(Json& target)
        {
            std::string value;
            if (!parseStringValue(value)) return false;
            target = Json();
            target.type_ = Json::Type::String;
            target.string_ = value;
            return true;
        }

        bool parseArray(Json& target)
        {
            if (!consume('[')) return fail("expected '['");
            target = Json();
            target.type_ = Json::Type::Array;
            skipWhitespace();
            if (consume(']')) return true;
            while (true) {
                Json element;
                if (!parseValue(element)) return false;
                target.array_.push_back(element);
                skipWhitespace();
                if (consume(',')) {
                    skipWhitespace();
                    continue;
                }
                if (consume(']')) return true;
                return fail("expected ',' or ']' in array");
            }
        }

        bool parseObject(Json& target)
        {
            if (!consume('{')) return fail("expected '{'");
            target = Json();
            target.type_ = Json::Type::Object;
            skipWhitespace();
            if (consume('}')) return true;
            while (true) {
                skipWhitespace();
                std::string key;
                if (!parseStringValue(key)) return false;
                skipWhitespace();
                if (!consume(':')) return fail("expected ':' after object key");
                Json value;
                if (!parseValue(value)) return false;
                for (const auto& existing : target.members_) {
                    if (existing.first == key) return fail("duplicate object key '" + key + "'");
                }
                target.members_.emplace_back(key, value);
                skipWhitespace();
                if (consume(',')) {
                    skipWhitespace();
                    continue;
                }
                if (consume('}')) return true;
                return fail("expected ',' or '}' in object");
            }
        }
    };

    error.clear();
    JsonParser parser(text, out, error);
    const bool okParse = parser.run();
    if (!okParse) out = Json();
    return okParse;
}

bool Json::parseFile(const std::string& path, Json& out, std::string& error)
{
    FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        error = "cannot open '" + path + "'";
        return false;
    }
    std::string contents;
    char buffer[4096];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        contents.append(buffer, read);
    }
    std::fclose(file);
    if (!parse(contents, out, error)) {
        error = path + ": " + error;
        return false;
    }
    return true;
}

bool Json::has(const std::string& key) const
{
    if (type_ != Type::Object) return false;
    for (const auto& member : members_) {
        if (member.first == key) return true;
    }
    return false;
}

const Json& Json::operator[](const std::string& key) const
{
    if (type_ != Type::Object) return nullValue();
    for (const auto& member : members_) {
        if (member.first == key) return member.second;
    }
    return nullValue();
}

const Json& Json::at(size_t index) const
{
    if (type_ != Type::Array || index >= array_.size()) return nullValue();
    return array_[index];
}

size_t Json::size() const
{
    if (type_ == Type::Array) return array_.size();
    if (type_ == Type::Object) return members_.size();
    return 0;
}

std::string Json::asString(const std::string& fallback) const
{
    return type_ == Type::String ? string_ : fallback;
}

f32 Json::asNumber(f32 fallback) const
{
    return type_ == Type::Number ? static_cast<f32>(number_) : fallback;
}

int Json::asInt(int fallback) const
{
    return type_ == Type::Number ? static_cast<int>(number_) : fallback;
}

bool Json::asBool(bool fallback) const
{
    return type_ == Type::Bool ? bool_ : fallback;
}

std::string Json::getString(const std::string& key, const std::string& fallback) const
{
    return (*this)[key].asString(fallback);
}

f32 Json::getNumber(const std::string& key, f32 fallback) const
{
    return (*this)[key].asNumber(fallback);
}

int Json::getInt(const std::string& key, int fallback) const
{
    return (*this)[key].asInt(fallback);
}

bool Json::getBool(const std::string& key, bool fallback) const
{
    return (*this)[key].asBool(fallback);
}

const Json& Json::get(const std::string& key) const
{
    return (*this)[key];
}

} // namespace ok
