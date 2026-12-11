#!/bin/sh
# Host test of the slot choice in src/idrive/aa_loader.c (Linux or WSL, gcc). The loader is compiled unchanged except
# for its paths, which point into a temporary folder; a stand-in libNbtAndroidAutoMain.so is put into each slot, and
# time() can be set. Each case sets up the slots, calls the loader's create() as iDrive does, and checks the slot
# info it writes (running=) and the slot's mark. Run: sh scripts/test_aa_loader.sh
set -eu
SRC=$(cd "$(dirname "$0")/../src/idrive" && pwd)/aa_loader.c
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
mkdir -p "$W/rt" "$W/ram3" "$W/usb0" "$W/usb1" "$W/inc/sys"
sed -e "s|/var/opt/hmi/data/rw/NbtAndroidAutoRT/|$W/rt/|" -e "s|/fs/ram3/|$W/ram3/|g" \
    -e "s|/fs/usb0/|$W/usb0/|" -e "s|/fs/usb1/|$W/usb1/|" "$SRC" > "$W/loader.c"
cat > "$W/inc/sys/pathmgr.h" <<'EOF'
#include <unistd.h>
static inline int pathmgr_symlink(const char *path, const char *link) { return symlink(path, link); }
static inline int pathmgr_unlink(const char *link) { return unlink(link); }
EOF
cat > "$W/clock.h" <<'EOF'
#include <time.h>
extern long fake_now;
static inline time_t fake_time(time_t *t) { return fake_now ? (time_t)fake_now : time(t); }
#define time(t) fake_time(t)
EOF
cat > "$W/plugin.c" <<'EOF'
struct PluginAppInfo { unsigned short major, minor; const char *name, *vendor;
                       void *(*create)(void *, const char *, const void *, const void *); void (*destroy)(void *); };
static int app;
static void *create(void *d, const char *n, const void *p, const void *c) { (void)d; (void)n; (void)p; (void)c; return &app; }
const struct PluginAppInfo pluginAppInfo = { 1, 0, "stand-in", "test", create, 0 };
EOF
cat > "$W/test.c" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#include <sys/stat.h>
struct PluginAppInfo { unsigned short major, minor; const char *name, *vendor;
                       void *(*create)(void *, const char *, const void *, const void *); void (*destroy)(void *); };
extern const struct PluginAppInfo pluginAppInfo;
long fake_now;
static const char *W, *SO;
static int failed;
static char buf[512];
static const char *at(const char *rel) { snprintf(buf, sizeof buf, "%s/%s", W, rel); return buf; }
static void sh(const char *cmd) { if (system(cmd) != 0) { fprintf(stderr, "failed: %s\n", cmd); exit(2); } }
static void reset(void)
{
    char c[1024];
    snprintf(c, sizeof c, "rm -rf '%s/rt' '%s/ram3' '%s/usb0' && mkdir -p '%s/rt' '%s/ram3' '%s/usb0'", W, W, W, W, W, W);
    sh(c);
    fake_now = 0;
}
static void slot(char s, const char *sel)
{
    char c[1024];
    snprintf(c, sizeof c, "mkdir -p '%s/rt/slot-%c' && cp '%s' '%s/rt/slot-%c/libNbtAndroidAutoMain.so'", W, s, SO, W, s);
    sh(c);
    if (sel) { snprintf(c, sizeof c, "printf '%s\\n' > '%s/rt/slot'", sel, W); sh(c); }
}
/* a file in the slot, dated now + age seconds (age < 0: in the past) */
static void file(char s, const char *name, long age)
{
    char p[512];
    struct utimbuf t;
    FILE *f;
    snprintf(p, sizeof p, "%s/rt/slot-%c/%s", W, s, name);
    f = fopen(p, "w"); if (f) fclose(f);
    t.actime = t.modtime = time(0) + age;
    utime(p, &t);
}
static long markAge(char s)   /* seconds since the mark was set, -1 without one */
{
    char p[512];
    struct stat st;
    snprintf(p, sizeof p, "%s/rt/slot-%c/unproven", W, s);
    return stat(p, &st) == 0 ? (long)(time(0) - st.st_mtime) : -1;
}
static char run(void)   /* the loader's create(), as iDrive calls it; the slot it ran, or 0 */
{
    FILE *f;
    char line[64] = {0};
    void *app = pluginAppInfo.create(0, "NbtAndroidAuto", 0, 0);
    f = fopen(at("ram3/nbt-aa-slot-info"), "r");
    if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    if (strncmp(line, "running=", 8) != 0) return '?';
    if (line[8] == 'a' || line[8] == 'b') return app ? line[8] : '!';
    return app ? '!' : 0;
}
static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
    if (!ok) ++failed;
}
int main(int argc, char **argv)
{
    char r;
    (void)argc;
    W = argv[1]; SO = argv[2];

    reset(); slot('a', "a");
    check("one slot, no mark: started, its mark set", run() == 'a' && markAge('a') >= 0 && markAge('a') < 5);
    reset(); slot('a', "a"); file('a', "unproven", -60);
    check("one slot, a mark 1 min old (a crash): not started", run() == 0);
    reset(); slot('a', "a"); file('a', "unproven", -660);
    r = run();
    check("one slot, a mark 11 min old (cut short by sleep): retried, its mark set again", r == 'a' && markAge('a') < 5);
    check("  the retry crashes (the new mark stays): not started again", run() == 0);
    reset(); slot('a', "a"); file('a', "unproven", -660); file('a', "installing", -660);
    check("one slot, an old mark and \"installing\" (half written): not started", run() == 0);
    reset(); slot('a', "a"); file('a', "unproven", -3600); file('a', "proven", -7200);
    check("one slot, proven, an old mark left: retried, no new mark", run() == 'a' && markAge('a') >= 3600);
    reset(); slot('a', "a"); file('a', "unproven", 3600);
    check("one slot, a mark dated in the future (negative age): not started", run() == 0);
    reset(); slot('a', "a"); file('a', "unproven", -(long)time(0) + 1000);
    check("one slot, a mark dated 1970 (clock not set then): not started", run() == 0);
    reset(); slot('a', "a"); file('a', "unproven", -(long)time(0) + 1500); fake_now = 2000;
    check("one slot, an old mark, the clock now at 1970: not started", run() == 0);
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -60);
    check("two slots, the selected one marked: the other started (as before)", run() == 'b');
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -3600);
    check("two slots, the selected one with an old mark, the other valid: the other (no retry)", run() == 'b');
    reset(); slot('a', 0); slot('b', "b"); file('a', "unproven", -1200); file('b', "unproven", -900);
    check("both marked, a 20 min ago, b (selected) 15 min ago: a, marked longest ago", run() == 'a');
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -1200); file('b', "unproven", -300);
    check("both marked, a (selected) 20 min ago, b 5 min ago: a", run() == 'a');
    check("  a crashes again: b's mark is still too young, nothing", run() == 0);
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -300); file('b', "unproven", -300);
    check("both marked 5 min ago: nothing", run() == 0);
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -1200); file('b', "unproven", -1200);
    check("both marked 20 min ago: the selected one", run() == 'a');
    reset(); slot('a', "a"); slot('b', 0); file('a', "unproven", -1200); file('b', "unproven", -1800);
    file('b', "installing", -1800);
    check("both marked, b longer ago but \"installing\": a", run() == 'a');
    reset(); slot('a', "a"); file('a', "proven", -60);
    check("one slot, proven: started, no mark", run() == 'a' && markAge('a') == -1);
    reset(); slot('a', "a"); file('a', "unproven", -3600); sh("touch \"$W/usb0/disable_aacp.txt\"");
    check("the stick: nothing, an old mark or not", run() == 0);
    printf(failed ? "FAILED: %d\n" : "all passed\n", failed);
    return failed != 0;
}
EOF
gcc -shared -fPIC -o "$W/plugin.so" "$W/plugin.c"
gcc -O2 -Wall -Wextra -fPIC -I"$W/inc" -include "$W/clock.h" -c "$W/loader.c" -o "$W/loader.o"
gcc -O2 -Wall -Wextra "$W/test.c" "$W/loader.o" -o "$W/test" -ldl
W="$W" "$W/test" "$W" "$W/plugin.so"
