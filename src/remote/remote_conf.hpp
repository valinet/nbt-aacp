// remote_conf.hpp - remote.conf, nbt_remote's settings: lines "key=value", '#' comments, as wifi.conf. Pure, host-tested.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
#ifndef NBT_REMOTE_CONF_HPP
#define NBT_REMOTE_CONF_HPP
#include <algorithm>
#include "web.hpp"

namespace conf {

struct Conf {
    std::string bind, user, password, language, stream;
    unsigned port;
    double fps, maxFps;
    unsigned statsMs;
    bool fast;
    Conf() : bind("0.0.0.0"), user("admin"), password("admin"), language("auto"), stream("idrive"), port(8000), fps(1), maxFps(30), statsMs(1000), fast(false) {}
};

inline bool number(const std::string& v, double lo, double hi, double* out) {
    char* e = 0;
    const double d = strtod(v.c_str(), &e);
    if (v.empty() || *e || !(d >= lo && d <= hi)) return false;
    *out = d;
    return true;
}
inline bool plain(const std::string& v, const char* not_these) {   // 1..64 printable characters
    if (v.empty() || v.size() > 64) return false;
    for (size_t i = 0; i < v.size(); ++i) if ((uint8_t)v[i] < 0x20 || (uint8_t)v[i] > 0x7E || strchr(not_these, v[i])) return false;
    return true;
}
// one setting: "" or what is wrong with it
inline std::string set(Conf* c, const std::string& k, const std::string& v) {
    double d;
    if (k == "port") { if (!number(v, 1, 65535, &d) || d != (unsigned)d) return "port: 1 to 65535"; c->port = (unsigned)d; }
    else if (k == "bind") { unsigned a[4]; char x; if (sscanf(v.c_str(), "%u.%u.%u.%u%c", a, a + 1, a + 2, a + 3, &x) != 4 || a[0] > 255 || a[1] > 255 || a[2] > 255 || a[3] > 255) return "bind: an IPv4 address (0.0.0.0: all)"; c->bind = v; }
    else if (k == "user") { if (!plain(v, ":")) return "user: 1 to 64 printable characters, no ':'"; c->user = v; }
    else if (k == "password") { if (!plain(v, "")) return "password: 1 to 64 printable characters"; c->password = v; }
    else if (k == "language") { if (!plain(v, "/\\. ")) return "language: auto or a folder of lang/ (en-US, ro-RO, pt-PT, fr-FR, et-EE)"; c->language = v; }
    else if (k == "stream") { if (!plain(v, "/\\?#%& ")) return "stream: the picture's name after /stream/"; c->stream = v; }
    else if (k == "fps") { if (!number(v, 0.1, 30, &d)) return "fps: 0.1 to 30"; c->fps = d; }
    else if (k == "max_fps") { if (!number(v, 0.1, 30, &d)) return "max_fps: 0.1 to 30"; c->maxFps = d; }
    else if (k == "stats_ms") { if (!number(v, 250, 60000, &d)) return "stats_ms: 250 to 60000"; c->statsMs = (unsigned)d; }
    else if (k == "fast") { if (v != "0" && v != "1") return "fast: 0 or 1"; c->fast = v == "1"; }
    else return "unknown key \"" + k + "\"";
    return "";
}
inline bool keyOf(const std::string& line, std::string* k, std::string* v) {
    const std::string l = web::trim(line);
    const size_t e = l.find('=');
    if (l.empty() || l[0] == '#' || e == std::string::npos) return false;
    *k = web::trim(l.substr(0, e));
    *v = web::trim(l.substr(e + 1));
    return true;
}
// the text of a remote.conf over the defaults: "" or the first problem ("line 3: port: 1 to 65535")
inline std::string parse(const std::string& text, Conf* c) {
    int n = 0;
    for (size_t i = 0; i < text.size();) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        const std::string l = web::trim(text.substr(i, e - i));
        std::string k, v;
        ++n;
        i = e + 1;
        if (l.empty() || l[0] == '#') continue;
        const std::string err = keyOf(l, &k, &v) ? set(c, k, v) : "no '='";
        if (!err.empty()) return "line " + web::num(n) + ": " + err;
    }
    if (c->fps > c->maxFps) return "fps is above max_fps";
    return "";
}
// the text with one setting changed (the Password and Language pages): its line replaced, or added at the end
inline std::string change(const std::string& text, const std::string& key, const std::string& value) {
    std::string out;
    bool done = false;
    for (size_t i = 0; i < text.size();) {
        size_t e = text.find('\n', i);
        if (e == std::string::npos) e = text.size();
        const std::string l = text.substr(i, e - i);
        std::string k, v;
        i = e + 1;
        if (keyOf(l, &k, &v) && k == key) { if (!done) out += key + "=" + value + "\n"; done = true; }
        else out += l + "\n";
    }
    return done ? out : out + key + "=" + value + "\n";
}
// the language the page is shown in: the setting; for "auto" iDrive's, from the plugin's /fs/ram3/nbt-aa-language
// ("pt-PT 17"): that folder of lang/, else one of the same language (fr-CA: fr-FR), else English
inline std::string language(const std::string& setting, const std::string& car, std::vector<std::string> folders) {
    if (setting != "auto") return setting;
    const std::string tag = web::trim(car).substr(0, web::trim(car).find(' '));
    std::sort(folders.begin(), folders.end());
    for (size_t i = 0; i < folders.size(); ++i) if (!tag.empty() && folders[i] == tag) return tag;
    const std::string first = tag.substr(0, tag.find('-')) + "-";
    for (size_t i = 0; i < folders.size(); ++i) if (first.size() > 1 && folders[i].compare(0, first.size(), first) == 0) return folders[i];
    return "en-US";
}

}   // namespace conf
#endif
