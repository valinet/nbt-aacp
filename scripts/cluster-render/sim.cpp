// Host simulation of nbt_cluster. Capture instrument-cluster commands into an instance model.
// Redirect file reads to the fixture tree and replace the MOST connection.
#include "most/client.hpp"
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

struct Item { int type, colour, width; std::vector<int> pts; };
struct Inst { bool vis; int colour, line, width; long bar; std::string text; std::vector<Item> items; Inst() : vis(false), colour(-1), line(-1), width(-1), bar(-1) {} };
static std::map<unsigned, Inst> g_model;

static std::string remap(const char* p) {
    const char* root = getenv("SIM_ROOT");
    if (root && p && (!strncmp(p, "/fs/", 4) || !strncmp(p, "/var/opt/", 9))) return std::string(root) + p;
    return p ? p : "";
}
extern "C" {
FILE* __real_fopen(const char*, const char*);
int __real_stat(const char*, struct stat*);
int __real_access(const char*, int);
DIR* __real_opendir(const char*);
int __real_usleep(useconds_t);
FILE* __wrap_fopen(const char* p, const char* m) { return __real_fopen(remap(p).c_str(), m); }
int __wrap_stat(const char* p, struct stat* s) { return __real_stat(remap(p).c_str(), s); }
int __wrap_access(const char* p, int m) { return __real_access(remap(p).c_str(), m); }
DIR* __wrap_opendir(const char* p) { return __real_opendir(remap(p).c_str()); }
}
static void dump() {
    const char* out = getenv("SIM_OUT");
    if (!out) return;
    std::string tmp = std::string(out) + ".tmp";
    FILE* f = __real_fopen(tmp.c_str(), "w");
    if (!f) return;
    fprintf(f, "{");
    bool first = true;
    for (std::map<unsigned, Inst>::iterator it = g_model.begin(); it != g_model.end(); ++it) {
        const Inst& in = it->second;
        fprintf(f, "%s\"%u\":{\"vis\":%d,\"bar\":%ld,\"text\":\"", first ? "" : ",", it->first, in.vis ? 1 : 0, in.bar);
        for (size_t i = 0; i < in.text.size(); ++i) {
            unsigned char c = in.text[i];
            if (c == '"' || c == '\\') fprintf(f, "\\%c", c); else if (c >= 32 && c < 127) fputc(c, f); else fprintf(f, "\\u%04x", c);
        }
        fprintf(f, "\",\"items\":[");
        for (size_t i = 0; i < in.items.size(); ++i) {
            const Item& t = in.items[i];
            fprintf(f, "%s{\"t\":%d,\"c\":%d,\"w\":%d,\"p\":[", i ? "," : "", t.type, t.colour, t.width);
            for (size_t k = 0; k < t.pts.size(); ++k) fprintf(f, "%s%d", k ? "," : "", t.pts[k]);
            fprintf(f, "]}");
        }
        fprintf(f, "]}");
        first = false;
    }
    fprintf(f, "}\n");
    fclose(f);
    rename(tmp.c_str(), out);
}
extern "C" int __wrap_usleep(useconds_t us) {
    if (us == 15000) return 0;               // the pause between commands
    if (us == 100000) dump();                // the main loop's poll
    return __real_usleep(us);
}
static unsigned u16(const std::vector<uint8_t>& d, size_t i) { return d.size() > i + 1 ? (d[i] << 8 | d[i + 1]) : 0; }
static int s16(const std::vector<uint8_t>& d, size_t i) { int v = (int)u16(d, i); return v >= 0x8000 ? v - 0x10000 : v; }

namespace nbt { DsiClient::DsiClient() {} }
namespace nbt { namespace most {
Client::Client() {}
bool Client::setTap(TapCb, void*) { return true; }
bool Client::start(const char*) { return true; }
LinkState Client::state() const { return kUp; }
unsigned Client::deviceId() const { return 0x0abc; }
bool Client::send(const Msg& m) {
    if (m.dst != 0x0101) return true;    // the KOMBI (kKombi) only, not a HUD
    const std::vector<uint8_t>& d = m.data;
    const unsigned inst = u16(d, 0);
    switch (m.fkt) {
    case 0x204: g_model[inst].vis = d.size() > 2 && d[2]; break;
    case 0x20E: { const unsigned to = u16(d, 2); g_model[to].vis = true; g_model[inst].vis = false; break; }
    case 0x220: g_model[inst].items.clear(); break;
    case 0x21B: g_model[inst].colour = d.size() > 2 ? d[2] : -1; break;
    case 0x218: g_model[inst].line = d.size() > 2 ? d[2] : -1; break;
    case 0x219: g_model[inst].width = d.size() > 2 ? d[2] : -1; break;
    case 0x227: g_model[inst].bar = d.size() > 5 ? (long)(d[4] << 8 | d[5]) : -1; break;
    case 0x210: {
        std::string s;
        for (size_t i = 3; i < d.size(); ++i) { if (!d[i]) { if (d[2] == 1) break; else continue; } s += (char)d[i]; }
        g_model[inst].text = s; break;
    }
    case 0x21D: {
        if (d.size() < 6) break;
        Item t; t.type = d[4]; t.colour = t.type == 2 ? g_model[inst].line : g_model[inst].colour; t.width = g_model[inst].width;
        for (size_t i = 0; i < d[5]; ++i) { t.pts.push_back(s16(d, 6 + 4 * i)); t.pts.push_back(s16(d, 8 + 4 * i)); }
        g_model[inst].items.push_back(t); break;
    }
    default: break;
    }
    return true;
}
}}
