// Host test for mini_zin.hpp — C++98 (-fno-exceptions -fno-rtti) clean.
#include "mini_zin.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_pass = 0, g_fail = 0;

static void check(const char* name, bool ok) {
    if (ok) ++g_pass;
    else { ++g_fail; printf("FAIL: %s\n", name); }
}

static bool hexEq(const std::vector<uint8_t>& v, const char* want) {
    char buf[64];
    size_t pos = 0;
    for (size_t i = 0; i < v.size() && pos + 3 < sizeof(buf); ++i)
        pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "%02x", v[i]);
    buf[pos] = 0;
    return strcmp(buf, want) == 0;
}

static void touch(const char* path) {
    if (FILE* f = fopen(path, "wb")) fclose(f);
}

int main() {
    using namespace mzin;
    check("welcome anim payload", hexEq(animPayload(kAnimWelcome), "909001"));
    check("pulse anim payload", hexEq(animPayload(kAnimPulse), "909002"));
    check("mode red anim payload", hexEq(animPayload(kAnimModeRed), "909003"));
    check("mode green anim payload", hexEq(animPayload(kAnimModeGreen), "909004"));
    check("call active anim payload", hexEq(animPayload(kAnimCallActive), "909010"));
    check("voice assistant anim payload", hexEq(animPayload(kAnimVoice), "909013"));
    check("nav orange arcs anim payload", hexEq(animPayload(kAnimNavArcs), "909015"));
    check("volume overlay ON", hexEq(overlayPayload(kOverlayVolume, 0x02, true), "9091200201"));
    check("call ring overlay ON", hexEq(overlayPayload(kOverlayCallRing, 0x01, true), "9091680101"));
    check("call ring overlay OFF", hexEq(overlayPayload(kOverlayCallRing, 0x01, false), "9091680100"));
    check("nav overlay ON", hexEq(overlayPayload(kOverlayNav, 0x00, true), "90916b0001"));
    check("nav overlay OFF", hexEq(overlayPayload(kOverlayNav, 0x00, false), "90916b0000"));
    check("pathEndsWith iba.mini", pathEndsWith("/mnt/data/iba.mini", "/iba.mini"));
    check("pathEndsWith trailing slash", pathEndsWith("/mnt/data/iba.mini/", "/iba.mini"));
    check("pathEndsWith not iba.mcv", !pathEndsWith("/mnt/data/iba.mcv", "/iba.mini"));

    const char* tmpDir = "_tmp_zin_rt";
#ifdef _WIN32
    mkdir(tmpDir);
#else
    mkdir(tmpDir, 0755);
#endif
    char pOff[64], pOn[64], pMini[64];
    snprintf(pOff, sizeof(pOff), "%s/mini-ring-off", tmpDir);
    snprintf(pOn, sizeof(pOn), "%s/mini-ring-on", tmpDir);
    snprintf(pMini, sizeof(pMini), "%s/mini-screen", tmpDir);

    remove(pOff); remove(pOn); remove(pMini);
    check("disabled with no markers", !isMiniZinEnabled(tmpDir, "__no_iba__", "__no_iba_mini__"));

    touch(pOn);
    check("enabled by mini-ring-on", isMiniZinEnabled(tmpDir, "__no_iba__", "__no_iba_mini__"));

    touch(pOff);
    check("mini-ring-off overrides mini-ring-on", !isMiniZinEnabled(tmpDir, "__no_iba__", "__no_iba_mini__"));
    remove(pOn);

    touch(pMini);
    check("mini-ring-off overrides mini-screen", !isMiniZinEnabled(tmpDir, "__no_iba__", "__no_iba_mini__"));
    remove(pOff);
    check("enabled by mini-screen", isMiniZinEnabled(tmpDir, "__no_iba__", "__no_iba_mini__"));

    remove(pMini);
    rmdir(tmpDir);

    printf("PASS: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
