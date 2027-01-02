/* Host test for src/wifi/wifi_ap_file.h (shared wifi.ap parser).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 *   gcc -std=gnu99 -Wall -Wextra -Isrc/wifi src/wifi/test_wifi_ap_file_host.c -o /tmp/twap && /tmp/twap
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "wifi_ap_file.h"

static int g_checks, g_failed;

static void check(const char* what, int ok)
{
    ++g_checks;
    if (!ok) {
        printf("FAIL %s\n", what);
        ++g_failed;
    }
}

static void write_tmp(const char* path, const char* content)
{
    FILE* f = fopen(path, "w");
    if (f) {
        fputs(content, f);
        fclose(f);
    }
}

int main(void)
{
    struct wifi_ap_info ap;
    const char* p1 = "/tmp/test_wifi_ap_primary";
    const char* p2 = "/tmp/test_wifi_ap_fallback";
    const char* sample = "ssid TEST-NET\npassphrase secretpass\nchannel 36\nbssid c0:3a:55:11:22:33\n";
    const char* sample_crlf = "ssid CRLF-NET\r\npassphrase secretpass\r\nchannel 3\r\nbssid a2:56:b2:44:55:66\r\n";

    check("channel 36 parsed", wifi_ap_channel(sample) == 36);
    check("channel 3 parsed from CRLF", wifi_ap_channel(sample_crlf) == 3);
    check("channel missing returns 0", wifi_ap_channel("ssid X\n") == 0);
    check("channel null returns 0", wifi_ap_channel(0) == 0);

    check("parse valid LF", wifi_ap_parse(sample, &ap) == 0 && !strcmp(ap.ssid, "TEST-NET") &&
                                !strcmp(ap.passphrase, "secretpass") && ap.channel == 36 &&
                                !strcmp(ap.bssid, "c0:3a:55:11:22:33"));
    check("parse valid CRLF", wifi_ap_parse(sample_crlf, &ap) == 0 && !strcmp(ap.ssid, "CRLF-NET") &&
                                  ap.channel == 3 && !strcmp(ap.bssid, "a2:56:b2:44:55:66"));
    check("parse rejects bad bssid length",
          wifi_ap_parse("ssid X\npassphrase p\nchannel 36\nbssid 00:11\n", &ap) != 0);
    check("parse rejects bad bssid char",
          wifi_ap_parse("ssid X\npassphrase p\nchannel 36\nbssid zz:11:22:33:44:55\n", &ap) != 0);
    check("parse rejects bad bssid sep",
          wifi_ap_parse("ssid X\npassphrase p\nchannel 36\nbssid 00-11-22-33-44-55\n", &ap) != 0);
    check("parse rejects zero channel",
          wifi_ap_parse("ssid X\npassphrase p\nchannel 0\nbssid 00:11:22:33:44:55\n", &ap) != 0);
    check("parse rejects empty ssid",
          wifi_ap_parse("ssid \npassphrase p\nchannel 36\nbssid 00:11:22:33:44:55\n", &ap) != 0);
    check("parse rejects empty psk",
          wifi_ap_parse("ssid X\npassphrase \nchannel 36\nbssid 00:11:22:33:44:55\n", &ap) != 0);

    unlink(p1);
    unlink(p2);
    check("read missing files fails", wifi_ap_read(p1, p2, &ap) != 0);
    write_tmp(p2, sample);
    check("read falls back to kept", wifi_ap_read(p1, p2, &ap) == 0 && ap.channel == 36);
    write_tmp(p1, sample_crlf);
    check("read prefers primary", wifi_ap_read(p1, p2, &ap) == 0 && ap.channel == 3);
    write_tmp(p1, "ssid BROKEN\n");
    check("read invalid primary falls back", wifi_ap_read(p1, p2, &ap) == 0 && ap.channel == 36);
    unlink(p1);
    unlink(p2);

    printf("%d/%d passed\n", g_checks - g_failed, g_checks);
    return g_failed ? 1 : 0;
}
