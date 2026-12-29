// A flat JSON object as the audit triggers write it ({"col":value,...}): name -> value as text ("" for null).
#pragma once
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

inline std::vector<std::pair<std::string, std::string>> FlatJson(const std::string& j) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t i = 0, n = j.size();
    auto skip = [&] { while (i < n && (j[i] == ' ' || j[i] == '\n' || j[i] == '\r' || j[i] == '\t')) i++; };
    auto str = [&]() -> std::string {           // at '"'
        std::string s; i++;
        while (i < n && j[i] != '"') {
            if (j[i] == '\\' && i + 1 < n) {
                const char e = j[i + 1];
                if (e == 'n') s += '\n'; else if (e == 't') s += '\t'; else if (e == 'u' && i + 5 < n) {
                    const unsigned cp = (unsigned)std::strtoul(j.substr(i + 2, 4).c_str(), nullptr, 16);
                    if (cp < 0x80) s += (char)cp; else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
                    else { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
                    i += 4;
                } else s += e;
                i += 2;
            } else s += j[i++];
        }
        i++; return s; };
    skip(); if (i >= n || j[i] != '{') return out; i++;
    while (i < n) {
        skip(); if (i < n && j[i] == '}') break;
        if (i >= n || j[i] != '"') break;
        std::string k = str(); skip(); if (i < n && j[i] == ':') i++; skip();
        std::string v;
        if (i < n && j[i] == '"') v = str();
        else { const size_t a = i; int d = 0; while (i < n && (d > 0 || (j[i] != ',' && j[i] != '}'))) { if (j[i] == '{' || j[i] == '[') d++; if (j[i] == '}' || j[i] == ']') d--; i++; }
               v = j.substr(a, i - a); while (!v.empty() && v.back() == ' ') v.pop_back(); if (v == "null") v.clear(); }
        out.push_back({ k, v });
        skip(); if (i < n && j[i] == ',') i++;
    }
    return out;
}
inline std::string JsonField(const std::vector<std::pair<std::string, std::string>>& f, const char* k) { for (auto& [a, b] : f) if (a == k) return b; return ""; }
