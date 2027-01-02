// Host file operations only, not a power-loss test. Compile with g++ test_bt_record_host.cpp.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum Fault { None, ReadOpen, ReadClose, Create, ShortWrite, Flush, FirstSync, Replace, LastSync, Close, RetrySync };
static Fault fault;
static bool renamed, injected;
static int writes, syncs;
static FILE* oldFile;
static bool fail(Fault op) {
    if (op != fault) return false;
    injected = true;
    errno = EIO;
    return true;
}
static FILE* t_open(const char* p, const char* mode) {
    if (*mode == 'r') return oldFile = fail(ReadOpen) ? 0 : fopen(p, mode);
    ++writes;
    return fail(Create) ? 0 : fopen(p, mode);
}
static size_t t_write(const void* p, size_t s, size_t n, FILE* f) {
    return fwrite(p, s, fail(ShortWrite) ? n - 1 : n, f);
}
static int t_flush(FILE* f) { return fail(Flush) ? EOF : fflush(f); }
static int t_sync(int fd) {
    ++syncs;
    return fail(oldFile ? RetrySync : renamed ? LastSync : FirstSync) ? -1 : fsync(fd);
}
static int t_rename(const char* from, const char* to) {
    if (fail(Replace)) return -1;
    int rc = rename(from, to);
    renamed = rc == 0;
    return rc;
}
static int t_close(FILE* f) {
    const bool old = f == oldFile;
    oldFile = 0;
    const int rc = fclose(f);
    return fail(old ? ReadClose : Close) ? EOF : rc;
}
#define fopen t_open
#define fwrite t_write
#define fflush t_flush
#define fsync t_sync
#define rename t_rename
#define fclose t_close
#include "bt_record.hpp"
#undef fopen
#undef fwrite
#undef fflush
#undef fsync
#undef rename
#undef fclose

static int checks, failures;
static void check(bool ok, const char* what) {
    ++checks;
    if (!ok) { printf("FAIL %s (fault %d)\n", what, (int)fault); ++failures; }
}
static char path[256], tmp[260];
static bool holds(const char* line) {
    char buf[64];
    FILE* f = fopen(path, "r");
    if (!f) return !line && errno == ENOENT;
    const size_t got = fread(buf, 1, sizeof(buf), f);
    const bool ok = !ferror(f) && line && got == strlen(line) && !memcmp(buf, line, got);
    return fclose(f) == 0 && ok;
}
static bool attempt(Fault step, const char* line) {
    fault = step;
    syncs = writes = 0;
    injected = renamed = false;
    return btRecordWrite(path, line);
}
int main() {
    char dir[] = "/tmp/nbt-bt-record-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    snprintf(path, sizeof(path), "%s/bt-audio-restore", dir);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    const char* a = "aa:bb:cc:dd:ee:ff 02\n";
    const char* b = "11:22:33:44:55:66\n";
    check(attempt(None, a) && holds(a) && syncs == 2, "first write");
    check(attempt(None, b) && holds(b) && syncs == 2, "replacement");
    for (int i = ReadOpen; i <= Close; ++i) {
        check(attempt(None, a) && holds(a), "reset fixture");
        check(!attempt((Fault)i, b) && injected, "fault reached and propagated");
        check(holds(i < LastSync ? a : b) && access(tmp, F_OK) != 0 && errno == ENOENT, "state after failure");
        if (i >= LastSync) {
            check(!attempt(RetrySync, b) && injected && writes == 0 && holds(b), "matching bytes cannot bypass sync");
            check(attempt(None, b) && syncs == 1 && writes == 0 && holds(b), "successful retry without rewriting");
        }
    }
    unlink(path);
    check(!attempt(ShortWrite, b) && injected && holds(0), "no record published on first short write");
    char longPath[400];
    memset(longPath, 'x', sizeof(longPath)-1);
    longPath[sizeof(longPath)-1] = 0;
    check(!btRecordWrite(longPath, b), "overlong path");
    check(rmdir(dir) == 0, "no temporary files");
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
