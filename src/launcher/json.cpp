#include "launcher/json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace swrots::launcher {

namespace {

constexpr int kMaxDepth = 16;

struct Parser {
    const char* at;
    const char* end;
    std::string error;

    bool Fail(const char* what)
    {
        if (error.empty())
            error = what;
        return false;
    }

    void SkipSpace()
    {
        while (at < end && (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n'))
            ++at;
    }

    static void AppendUtf8(std::string& out, unsigned code)
    {
        if (code < 0x80) {
            out += char(code);
        } else if (code < 0x800) {
            out += char(0xC0 | (code >> 6));
            out += char(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += char(0xE0 | (code >> 12));
            out += char(0x80 | ((code >> 6) & 0x3F));
            out += char(0x80 | (code & 0x3F));
        } else {
            out += char(0xF0 | (code >> 18));
            out += char(0x80 | ((code >> 12) & 0x3F));
            out += char(0x80 | ((code >> 6) & 0x3F));
            out += char(0x80 | (code & 0x3F));
        }
    }

    bool Hex4(unsigned& value)
    {
        if (end - at < 4)
            return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = *at++;
            value <<= 4;
            if (c >= '0' && c <= '9')
                value |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= unsigned(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }

    bool String(std::string& out)
    {
        ++at; // the opening quote
        while (at < end && *at != '"') {
            const unsigned char c = static_cast<unsigned char>(*at++);
            if (c < 0x20)
                return Fail("control character in a string");
            if (c != '\\') {
                out += char(c);
                continue;
            }
            if (at >= end)
                break;
            const char e = *at++;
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
                unsigned code = 0;
                if (!Hex4(code))
                    return Fail("bad \\u escape");
                if (code >= 0xD800 && code < 0xDC00) { // a surrogate pair
                    unsigned low = 0;
                    if (end - at < 6 || at[0] != '\\' || at[1] != 'u')
                        return Fail("bad \\u escape");
                    at += 2;
                    if (!Hex4(low) || low < 0xDC00 || low > 0xDFFF)
                        return Fail("bad \\u escape");
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                }
                AppendUtf8(out, code);
                break;
            }
            default:
                return Fail("bad escape in a string");
            }
        }
        if (at >= end)
            return Fail("unterminated string");
        ++at; // the closing quote
        return true;
    }

    bool Value(Json& out, int depth)
    {
        if (depth > kMaxDepth)
            return Fail("nested too deeply");
        SkipSpace();
        if (at >= end)
            return Fail("unexpected end");
        const char c = *at;
        if (c == '{') {
            out.type = Json::Type::Object;
            ++at;
            SkipSpace();
            if (at < end && *at == '}') {
                ++at;
                return true;
            }
            for (;;) {
                SkipSpace();
                if (at >= end || *at != '"')
                    return Fail("expected a member name");
                std::string key;
                if (!String(key))
                    return false;
                SkipSpace();
                if (at >= end || *at != ':')
                    return Fail("expected ':'");
                ++at;
                Json value;
                if (!Value(value, depth + 1))
                    return false;
                out.object.emplace_back(std::move(key), std::move(value));
                SkipSpace();
                if (at < end && *at == ',') {
                    ++at;
                    continue;
                }
                if (at < end && *at == '}') {
                    ++at;
                    return true;
                }
                return Fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            out.type = Json::Type::Array;
            ++at;
            SkipSpace();
            if (at < end && *at == ']') {
                ++at;
                return true;
            }
            for (;;) {
                Json value;
                if (!Value(value, depth + 1))
                    return false;
                out.array.push_back(std::move(value));
                SkipSpace();
                if (at < end && *at == ',') {
                    ++at;
                    continue;
                }
                if (at < end && *at == ']') {
                    ++at;
                    return true;
                }
                return Fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            out.type = Json::Type::String;
            return String(out.string);
        }
        auto word = [&](const char* text) {
            const size_t n = strlen(text);
            if (size_t(end - at) >= n && memcmp(at, text, n) == 0) {
                at += n;
                return true;
            }
            return false;
        };
        if (word("true")) {
            out.type = Json::Type::Bool;
            out.boolean = true;
            return true;
        }
        if (word("false")) {
            out.type = Json::Type::Bool;
            return true;
        }
        if (word("null"))
            return true;
        if (c == '-' || (c >= '0' && c <= '9')) {
            std::string digits;
            while (at < end && (strchr("+-.eE", *at) || (*at >= '0' && *at <= '9')) && digits.size() < 40)
                digits += *at++;
            char* stop = nullptr;
            out.type = Json::Type::Number;
            out.number = strtod(digits.c_str(), &stop);
            if (!stop || *stop)
                return Fail("bad number");
            return true;
        }
        return Fail("unexpected character");
    }
};

} // namespace

const Json* Json::Find(const char* key) const
{
    if (type != Type::Object)
        return nullptr;
    for (const auto& member : object)
        if (member.first == key)
            return &member.second;
    return nullptr;
}

std::string Json::Text(const char* key, const std::string& fallback) const
{
    const Json* v = Find(key);
    return v && v->type == Type::String ? v->string : fallback;
}

double Json::Number(const char* key, double fallback) const
{
    const Json* v = Find(key);
    return v && v->type == Type::Number ? v->number : fallback;
}

bool Json::Bool(const char* key, bool fallback) const
{
    const Json* v = Find(key);
    return v && v->type == Type::Bool ? v->boolean : fallback;
}

bool ParseJson(const std::string& text, Json& out, std::string& error)
{
    Parser p { text.data(), text.data() + text.size(), {} };
    if (text.size() >= 3 && memcmp(text.data(), "\xEF\xBB\xBF", 3) == 0)
        p.at += 3;
    out = Json();
    if (p.Value(out, 0)) {
        p.SkipSpace();
        if (p.at == p.end)
            return true;
        p.Fail("text after the end");
    }
    error = p.error;
    return false;
}

std::string JsonQuote(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char escape[8];
                snprintf(escape, sizeof escape, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
                out += escape;
            } else {
                out += c;
            }
        }
    }
    return out + "\"";
}

} // namespace swrots::launcher
