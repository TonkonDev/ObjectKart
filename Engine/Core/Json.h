#pragma once

#include "Core/Types.h"

#include <string>
#include <vector>

namespace ok {

// Small self-contained JSON parser. Deliberately strict: malformed content is
// reported with a line/column instead of being silently skipped, because the
// game's content packs are the source of truth for gameplay data.
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;

    static bool parse(const std::string& text, Json& out, std::string& error);
    static bool parseFile(const std::string& path, Json& out, std::string& error);

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isString() const { return type_ == Type::String; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isBool() const { return type_ == Type::Bool; }

    bool has(const std::string& key) const;
    const Json& operator[](const std::string& key) const;
    const Json& at(size_t index) const;

    size_t size() const;
    const std::vector<Json>& array() const { return array_; }

    std::string asString(const std::string& fallback = std::string()) const;
    f32 asNumber(f32 fallback = 0.0f) const;
    int asInt(int fallback = 0) const;
    bool asBool(bool fallback = false) const;

    std::string getString(const std::string& key, const std::string& fallback = std::string()) const;
    f32 getNumber(const std::string& key, f32 fallback = 0.0f) const;
    int getInt(const std::string& key, int fallback = 0) const;
    bool getBool(const std::string& key, bool fallback = false) const;
    const Json& get(const std::string& key) const;

    // Iterates object entries (empty for non-objects).
    const std::vector<std::pair<std::string, Json>>& members() const { return members_; }

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    f64 number_ = 0.0;
    std::string string_;
    std::vector<Json> array_;
    std::vector<std::pair<std::string, Json>> members_;

    friend class JsonParser;
};

} // namespace ok
