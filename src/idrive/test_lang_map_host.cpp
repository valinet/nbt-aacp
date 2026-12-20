// Host test of lang_map.hpp, the CDS vehicle.language number -> BCP-47 tag map.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -Isrc/idrive src/idrive/test_lang_map_host.cpp -o /tmp/tlm && /tmp/tlm
#include "lang_map.hpp"
#include <stdio.h>
#include <string.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static bool tagIs(int value, const char* want) { const char* t = langmap::tag(value); return t && !strcmp(t, want); }

int main() {
    // the languages this project ships a translation for today
    check("German is de-DE", tagIs(1, "de-DE"));
    check("US English is en-US", tagIs(3, "en-US"));
    // European vs Brazilian Portuguese are distinct (the reason pt-PT is its own value)
    check("European Portuguese is 17 / pt-PT", tagIs(17, "pt-PT"));
    check("Brazilian Portuguese is 24 / pt-BR", tagIs(24, "pt-BR"));
    check("17 is not Brazilian", strcmp(langmap::tag(17), "pt-BR") != 0);

    // a few more from BimmerGestalt's map, to catch an off-by-one in the table
    check("Italian is it-IT", tagIs(5, "it-IT"));
    check("French (France) is fr-FR", tagIs(6, "fr-FR"));
    check("French (Canada) is fr-CA", tagIs(15, "fr-CA"));
    check("Russian is ru-RU", tagIs(14, "ru-RU"));
    check("Romanian is ro-RO", tagIs(22, "ro-RO"));

    // an unknown / unmapped number yields 0, so the caller keeps its default instead of a wrong tag
    check("unmapped number -> 0", langmap::tag(99) == 0);
    check("gap in the enum (25) -> 0", langmap::tag(25) == 0);
    check("negative -> 0", langmap::tag(-1) == 0);
    check("zero (NONE) -> 0", langmap::tag(0) == 0);

    // table integrity: no duplicate values, every tag non-empty and looks like a BCP-47 tag (xx or xx-YY)
    size_t n;
    const langmap::Entry* t = langmap::table(&n);
    check("table is not empty", n > 0);
    for (size_t i = 0; i < n; ++i) {
        check("tag non-empty", t[i].tag && t[i].tag[0]);
        const size_t len = strlen(t[i].tag);
        check("tag length plausible", len == 2 || len == 5);
        for (size_t j = i + 1; j < n; ++j)
            check("no duplicate value", t[i].value != t[j].value);
    }

    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_n, g_fail);
    return g_fail ? 1 : 0;
}
