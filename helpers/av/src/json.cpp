#include "json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

struct Reader {
    const char* p;
    const char* end;

    void space()
    {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool word(const char* w)
    {
        size_t n = strlen(w);
        if (size_t(end - p) < n || memcmp(p, w, n) != 0) return false;
        p += n;
        return true;
    }
    static int hex(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
    bool unit(uint32_t& out)
    {
        if (end - p < 4) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            int h = hex(p[i]);
            if (h < 0) return false;
            out = out << 4 | uint32_t(h);
        }
        p += 4;
        return true;
    }
    static void utf8(std::string& s, uint32_t c)
    {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    bool string(std::string& out)
    {
        if (p >= end || *p != '"') return false;
        ++p;
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (uint8_t(c) < 0x20) return false;
            if (c != '\\') { out += c; continue; }
            if (p >= end) return false;
            switch (*p++) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t u;
                if (!unit(u)) return false;
                if (u >= 0xD800 && u < 0xDC00) {
                    uint32_t low = 0;
                    const char* mark = p;
                    if (end - p >= 6 && p[0] == '\\' && p[1] == 'u' && (p += 2, unit(low)) && low >= 0xDC00 && low < 0xE000)
                        u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
                    else { p = mark; u = 0xFFFD; }
                }
                else if (u >= 0xDC00 && u < 0xE000) u = 0xFFFD;
                utf8(out, u);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool number(Json& v)
    {
        const char* start = p;
        if (p < end && *p == '-') ++p;
        if (p >= end || *p < '0' || *p > '9') return false;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) ++p;
        auto r = std::from_chars(start, p, v.n);
        if (r.ptr != p) return false;
        if (r.ec != std::errc() || !std::isfinite(v.n)) v.n = 0;
        v.kind = Json::Number;
        v.s.assign(start, p);
        return true;
    }
    bool value(Json& v, int depth)
    {
        if (depth > 32) return false;
        space();
        if (p >= end) return false;
        switch (*p) {
        case 'n': return word("null");
        case 't': v.kind = Json::Bool; v.b = true; return word("true");
        case 'f': v.kind = Json::Bool; return word("false");
        case '"': v.kind = Json::String; return string(v.s);
        case '[':
            v.kind = Json::List;
            ++p;
            space();
            if (p < end && *p == ']') { ++p; return true; }
            for (;;) {
                if (!value(v.list.emplace_back(), depth + 1)) return false;
                space();
                if (p >= end) return false;
                if (*p == ']') { ++p; return true; }
                if (*p++ != ',') return false;
            }
        case '{':
            v.kind = Json::Object;
            ++p;
            space();
            if (p < end && *p == '}') { ++p; return true; }
            for (;;) {
                space();
                auto& field = v.fields.emplace_back();
                if (!string(field.first)) return false;
                space();
                if (p >= end || *p++ != ':') return false;
                if (!value(field.second, depth + 1)) return false;
                space();
                if (p >= end) return false;
                if (*p == '}') { ++p; return true; }
                if (*p++ != ',') return false;
            }
        default: return number(v);
        }
    }
};

const Json nothing;

} // namespace

bool Json::parse(std::string_view text, Json& out)
{
    out = Json();
    Reader r{text.data(), text.data() + text.size()};
    if (!r.value(out, 0)) return false;
    r.space();
    return r.p == r.end;
}

const Json& Json::operator[](std::string_view key) const
{
    for (auto& f : fields)
        if (f.first == key) return f.second;
    return nothing;
}

std::string Json::str(std::string_view key, std::string_view other) const
{
    auto& v = (*this)[key];
    return v.kind == String || v.kind == Number ? v.s : std::string(other);
}

double Json::num(std::string_view key, double other) const
{
    auto& v = (*this)[key];
    if (v.kind == Number) return v.n;
    if (v.kind == String) {
        double d;
        auto r = std::from_chars(v.s.data(), v.s.data() + v.s.size(), d);
        if (r.ec == std::errc() && r.ptr == v.s.data() + v.s.size() && std::isfinite(d)) return d;
    }
    return other;
}

int Json::integer(std::string_view key, int other, int least, int most) const
{
    double d = num(key, other);
    if (d < least) return least;
    if (d > most) return most;
    return int(d);
}

bool Json::flag(std::string_view key, bool other) const
{
    auto& v = (*this)[key];
    return v.kind == Bool ? v.b : other;
}

std::string quote(std::string_view s)
{
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (uint8_t(c) < 0x20) {
                char b[8];
                snprintf(b, sizeof b, "\\u%04x", c);
                out += b;
            }
            else out += c;
        }
    }
    return out + "\"";
}

Obj& Obj::f(std::string_view key, double value)
{
    char b[40];
    snprintf(b, sizeof b, "%.3f", std::isfinite(value) ? value : 0.0);
    return raw(key, b);
}

Obj& Obj::raw(std::string_view key, std::string_view json)
{
    if (!out_.empty()) out_ += ',';
    out_ += quote(key);
    out_ += ':';
    out_ += json;
    return *this;
}
