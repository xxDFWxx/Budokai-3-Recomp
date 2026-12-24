#include "json.h"

#include <cstdlib>

namespace b3 {
const Json* Json::get(const std::string& key) const {
    if (type != Object) return nullptr;
    for (const auto& [k, v] : obj) if (k == key) return &v;
    return nullptr;
}
std::string Json::str(const std::string& key) const {
    const Json* j = get(key);
    return j && j->type == String ? j->s : "";
}
double Json::num(const std::string& key) const {
    const Json* j = get(key);
    return j && j->type == Number ? j->n : 0;
}
bool Json::boolean(const std::string& key) const {
    const Json* j = get(key);
    return j && j->type == Bool && j->b;
}

namespace {
struct Parser {
    const std::string& t;
    size_t i = 0;
    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }
    bool lit(const char* w) {
        size_t n = 0;
        while (w[n]) n++;
        if (t.compare(i, n, w) != 0) return false;
        i += n;
        return true;
    }
    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80) o += char(cp);
        else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
        else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 0x3F)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
    }
    bool hex4(unsigned* v) {
        if (i + 4 > t.size()) return false;
        *v = 0;
        for (int k = 0; k < 4; k++) {
            char c = t[i++];
            *v <<= 4;
            if (c >= '0' && c <= '9') *v |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') *v |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') *v |= unsigned(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool string(std::string* o) {
        if (i >= t.size() || t[i] != '"') return false;
        i++;
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"') return true;
            if (c != '\\') { *o += c; continue; }
            if (i >= t.size()) return false;
            char e = t[i++];
            switch (e) {
                case '"': *o += '"'; break;
                case '\\': *o += '\\'; break;
                case '/': *o += '/'; break;
                case 'b': *o += '\b'; break;
                case 'f': *o += '\f'; break;
                case 'n': *o += '\n'; break;
                case 'r': *o += '\r'; break;
                case 't': *o += '\t'; break;
                case 'u': {
                    unsigned cp;
                    if (!hex4(&cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u') {
                        i += 2;
                        unsigned lo;
                        if (!hex4(&lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(*o, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool value(Json* o, int depth) {
        if (depth > 64) return false;
        ws();
        if (i >= t.size()) return false;
        char c = t[i];
        if (c == '{') {
            o->type = Json::Object;
            i++;
            ws();
            if (i < t.size() && t[i] == '}') { i++; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!string(&k)) return false;
                ws();
                if (i >= t.size() || t[i] != ':') return false;
                i++;
                Json v;
                if (!value(&v, depth + 1)) return false;
                o->obj.emplace_back(std::move(k), std::move(v));
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == '}') { i++; return true; }
                return false;
            }
        }
        if (c == '[') {
            o->type = Json::Array;
            i++;
            ws();
            if (i < t.size() && t[i] == ']') { i++; return true; }
            for (;;) {
                Json v;
                if (!value(&v, depth + 1)) return false;
                o->arr.push_back(std::move(v));
                ws();
                if (i < t.size() && t[i] == ',') { i++; continue; }
                if (i < t.size() && t[i] == ']') { i++; return true; }
                return false;
            }
        }
        if (c == '"') { o->type = Json::String; return string(&o->s); }
        if (lit("true")) { o->type = Json::Bool; o->b = true; return true; }
        if (lit("false")) { o->type = Json::Bool; o->b = false; return true; }
        if (lit("null")) { o->type = Json::Null; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = t.c_str() + i;
            char* end = nullptr;
            o->type = Json::Number;
            o->n = std::strtod(start, &end);
            if (end == start) return false;
            i += size_t(end - start);
            return true;
        }
        return false;
    }
};
}  // namespace

bool parse_json(const std::string& text, Json* out) {
    Parser p{text};
    Json j;
    if (!p.value(&j, 0)) return false;
    p.ws();
    if (p.i != text.size()) return false;
    *out = std::move(j);
    return true;
}
}  // namespace b3
