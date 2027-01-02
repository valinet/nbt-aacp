// One writer (the knob main loop). A failed sync or close after rename can leave the new record visible.
// Recheck even identical records. Success means the file operations succeeded, not a power-cut guarantee.
// Host test: test_bt_record_host.cpp
#ifndef BT_RECORD_HPP
#define BT_RECORD_HPP

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

inline bool btRecordWrite(const char* path, const char* line) {
    char tmp[256], previous[32];
    const int len = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    const size_t n = strlen(line);
    if (len < 0 || len >= (int)sizeof(tmp) || !n || n >= sizeof(previous)) return false;

    // A retry can see matching bytes after a failed post-rename sync. Sync again without rewriting them.
    FILE* old = fopen(path, "r+");
    if (old) {
        const size_t got = fread(previous, 1, sizeof(previous), old);
        const bool same = got == n && !memcmp(previous, line, n);
        const bool ready = !ferror(old) && (!same || fsync(fileno(old)) == 0);
        if (fclose(old) != 0 || !ready) return false;
        if (same) return true;
    } else if (errno != ENOENT) return false;

    FILE* f = fopen(tmp, "w");
    if (!f) return false;
    bool ok = fwrite(line, 1, n, f) == n && !ferror(f);
    ok = fflush(f) == 0 && ok;
    ok = ok && fsync(fileno(f)) == 0;
    const bool renamed = ok && rename(tmp, path) == 0;
    ok = renamed && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    if (!renamed) unlink(tmp);
    return ok;
}

#endif
