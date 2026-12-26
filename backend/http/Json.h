#pragma once
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    Json(bool b) : type_(Type::Bool), bool_(b) {}
    Json(int v) : type_(Type::Number), num_(v) {}
    Json(unsigned v) : type_(Type::Number), num_(v) {}
    Json(long v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(unsigned long v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(long long v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(unsigned long long v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), num_(v) {}
    Json(const char* s) : type_(Type::String), str_(s) {}
    Json(const std::string& s) : type_(Type::String), str_(s) {}

    static Json object() { Json j; j.type_ = Type::Object; return j; }
    static Json array() { Json j; j.type_ = Type::Array; return j; }

    Type type() const { return type_; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isString() const { return type_ == Type::String; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNull() const { return type_ == Type::Null; }

    Json& set(const std::string& key, Json v) {
        if (type_ != Type::Object) { *this = object(); }
        for (size_t i = 0; i < keys_.size(); ++i)
            if (keys_[i] == key) { items_[i] = std::move(v); return *this; }
        keys_.push_back(key);
        items_.push_back(std::move(v));
        return *this;
    }

    Json& push(Json v) {
        if (type_ != Type::Array) { *this = array(); }
        items_.push_back(std::move(v));
        return *this;
    }

    size_t size() const { return items_.size(); }
    const Json& at(size_t i) const { return items_[i]; }

    const Json* find(const std::string& key) const {
        if (type_ != Type::Object) return nullptr;
        for (size_t i = 0; i < keys_.size(); ++i)
            if (keys_[i] == key) return &items_[i];
        return nullptr;
    }

    std::string getString(const std::string& key, const std::string& def = "") const {
        const Json* v = find(key);
        return v && v->isString() ? v->str_ : def;
    }
    int64_t getInt(const std::string& key, int64_t def = 0) const {
        const Json* v = find(key);
        return v && v->isNumber() ? static_cast<int64_t>(v->num_) : def;
    }
    double getNumber(const std::string& key, double def = 0.0) const {
        const Json* v = find(key);
        return v && v->isNumber() ? v->num_ : def;
    }
    bool getBool(const std::string& key, bool def = false) const {
        const Json* v = find(key);
        return v && v->isBool() ? v->bool_ : def;
    }

    const std::string& asString() const { return str_; }
    double asNumber() const { return num_; }
    bool asBool() const { return bool_; }

    std::string dump() const {
        std::string out;
        write(out);
        return out;
    }

    static bool parse(const std::string& text, Json& out) {
        Parser p{text, 0};
        p.skipSpace();
        Json v;
        if (!p.value(v, 0)) return false;
        p.skipSpace();
        if (p.pos != text.size()) return false;
        out = std::move(v);
        return true;
    }

private:
    struct Parser {
        const std::string& s;
        size_t pos;

        void skipSpace() {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
        }
        bool lit(const char* w) {
            size_t n = std::char_traits<char>::length(w);
            if (s.compare(pos, n, w) != 0) return false;
            pos += n;
            return true;
        }
        bool value(Json& out, int depth) {
            if (depth > 64 || pos >= s.size()) return false;
            char c = s[pos];
            if (c == '{') return object(out, depth);
            if (c == '[') return array(out, depth);
            if (c == '"') { std::string t; if (!string(t)) return false; out = Json(t); return true; }
            if (c == 't') { if (!lit("true")) return false; out = Json(true); return true; }
            if (c == 'f') { if (!lit("false")) return false; out = Json(false); return true; }
            if (c == 'n') { if (!lit("null")) return false; out = Json(); return true; }
            return number(out);
        }
        bool number(Json& out) {
            size_t start = pos;
            if (pos < s.size() && s[pos] == '-') ++pos;
            size_t digits = 0;
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) { ++pos; ++digits; }
            if (digits == 0) return false;
            if (pos < s.size() && s[pos] == '.') {
                ++pos;
                size_t frac = 0;
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) { ++pos; ++frac; }
                if (frac == 0) return false;
            }
            if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
                ++pos;
                if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
                size_t ex = 0;
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) { ++pos; ++ex; }
                if (ex == 0) return false;
            }
            out = Json(std::strtod(s.substr(start, pos - start).c_str(), nullptr));
            return true;
        }
        static void utf8(std::string& o, uint32_t cp) {
            if (cp < 0x80) o += static_cast<char>(cp);
            else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) {
                o += static_cast<char>(0xE0 | (cp >> 12));
                o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                o += static_cast<char>(0x80 | (cp & 0x3F));
            } else {
                o += static_cast<char>(0xF0 | (cp >> 18));
                o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                o += static_cast<char>(0x80 | (cp & 0x3F));
            }
        }
        bool hex4(uint32_t& v) {
            if (pos + 4 > s.size()) return false;
            v = 0;
            for (int i = 0; i < 4; ++i) {
                char c = s[pos++];
                v <<= 4;
                if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
                else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
                else return false;
            }
            return true;
        }
        bool string(std::string& out) {
            if (s[pos] != '"') return false;
            ++pos;
            while (pos < s.size()) {
                unsigned char c = static_cast<unsigned char>(s[pos++]);
                if (c == '"') return true;
                if (c < 0x20) return false;
                if (c != '\\') { out += static_cast<char>(c); continue; }
                if (pos >= s.size()) return false;
                char e = s[pos++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        uint32_t cp;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            uint32_t lo;
                            if (pos + 2 > s.size() || s[pos] != '\\' || s[pos + 1] != 'u') return false;
                            pos += 2;
                            if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return false;
                        }
                        utf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            }
            return false;
        }
        bool array(Json& out, int depth) {
            ++pos;
            Json arr = Json::array();
            skipSpace();
            if (pos < s.size() && s[pos] == ']') { ++pos; out = std::move(arr); return true; }
            for (;;) {
                skipSpace();
                Json v;
                if (!value(v, depth + 1)) return false;
                arr.push(std::move(v));
                skipSpace();
                if (pos >= s.size()) return false;
                if (s[pos] == ',') { ++pos; continue; }
                if (s[pos] == ']') { ++pos; break; }
                return false;
            }
            out = std::move(arr);
            return true;
        }
        bool object(Json& out, int depth) {
            ++pos;
            Json obj = Json::object();
            skipSpace();
            if (pos < s.size() && s[pos] == '}') { ++pos; out = std::move(obj); return true; }
            for (;;) {
                skipSpace();
                std::string key;
                if (pos >= s.size() || !string(key)) return false;
                skipSpace();
                if (pos >= s.size() || s[pos] != ':') return false;
                ++pos;
                skipSpace();
                Json v;
                if (!value(v, depth + 1)) return false;
                obj.set(key, std::move(v));
                skipSpace();
                if (pos >= s.size()) return false;
                if (s[pos] == ',') { ++pos; continue; }
                if (s[pos] == '}') { ++pos; break; }
                return false;
            }
            out = std::move(obj);
            return true;
        }
    };

    static void writeString(std::string& out, const std::string& s) {
        out += '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof buf, "\\u%04x", c);
                        out += buf;
                    } else {
                        out += static_cast<char>(c);
                    }
            }
        }
        out += '"';
    }

    void write(std::string& out) const {
        switch (type_) {
            case Type::Null: out += "null"; break;
            case Type::Bool: out += bool_ ? "true" : "false"; break;
            case Type::Number: {
                if (!std::isfinite(num_)) { out += "null"; break; }
                char buf[40];
                if (num_ == std::floor(num_) && std::fabs(num_) < 1e15)
                    std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(num_));
                else
                    std::snprintf(buf, sizeof buf, "%.15g", num_);
                out += buf;
                break;
            }
            case Type::String: writeString(out, str_); break;
            case Type::Array:
                out += '[';
                for (size_t i = 0; i < items_.size(); ++i) {
                    if (i) out += ',';
                    items_[i].write(out);
                }
                out += ']';
                break;
            case Type::Object:
                out += '{';
                for (size_t i = 0; i < items_.size(); ++i) {
                    if (i) out += ',';
                    writeString(out, keys_[i]);
                    out += ':';
                    items_[i].write(out);
                }
                out += '}';
                break;
        }
    }

    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0;
    std::string str_;
    std::vector<std::string> keys_;
    std::vector<Json> items_;
};
