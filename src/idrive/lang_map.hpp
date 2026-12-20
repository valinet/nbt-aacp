// lang_map.hpp - the iDrive language (CDS vehicle.language, id 83) as a BCP-47 tag.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// CDS vehicle.language is '{"language":<n>}'; this maps <n> to a BCP-47 tag (de-DE, en-US, pt-PT, ...). The plugin
// (aa_entry_plugin.cpp) writes the tag to /fs/ram3/nbt-aa-language so the web remote and the native overlays can follow
// the iDrive language; the HMI menus follow it on their own through the TextDB (make_aa_entry_resources.py). The numbers
// are BimmerGestalt's (AAIdrive CDSValues.kt): European Portuguese is 17 (pt-PT), Brazilian is 24 (pt-BR), distinct.
// Pure, host-tested (test_lang_map_host.cpp).
#ifndef NBT_LANG_MAP_HPP
#define NBT_LANG_MAP_HPP

#include <stddef.h>

namespace langmap {

struct Entry { int value; const char* tag; };

inline const Entry* table(size_t* count) {
    static const Entry kTable[] = {
        {1, "de-DE"}, {2, "en-GB"}, {3, "en-US"}, {4, "es-ES"}, {5, "it-IT"}, {6, "fr-FR"}, {7, "nl-BE"},
        {8, "nl-NL"}, {9, "ar"},    {10, "zh-TW"}, {11, "zh-CN"}, {12, "ko-KR"}, {13, "ja-JP"}, {14, "ru-RU"},
        {15, "fr-CA"}, {16, "es-MX"}, {17, "pt-PT"}, {18, "pl-PL"}, {19, "el-GR"}, {20, "tr-TR"}, {21, "hu-HU"},
        {22, "ro-RO"}, {23, "sv-SE"}, {24, "pt-BR"}, {27, "sk-SK"}, {28, "cs-CZ"}, {29, "sl-SI"}, {30, "da-DK"},
        {31, "nb-NO"}, {32, "fi-FI"}, {33, "id-ID"}, {34, "th-TH"},
    };
    *count = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}

// the BCP-47 tag for a CDS vehicle.language number, or 0 if the number is not mapped
inline const char* tag(int value) {
    size_t n;
    const Entry* t = table(&n);
    for (size_t i = 0; i < n; ++i)
        if (t[i].value == value) return t[i].tag;
    return 0;
}

}   // namespace langmap

#endif
