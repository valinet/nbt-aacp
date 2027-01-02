/* Exercise the actual loader with in-memory substitutes for file and library operations.
 * gcc -std=gnu99 -Wall -Wextra -Isrc/idrive/test_loader_stub src/idrive/test_aa_loader_host.c -o /tmp/taaloader && /tmp/taaloader
 */
#include <dlfcn.h>
#include <stdlib.h>
#include "../srm/aa_service.h"

enum fault { NONE, OPEN_FAIL, FLUSH_FAIL, CLOSE_FAIL, LINK_FAIL };
static enum fault fault;
static int guarded, proven, marked, second, linked, attempts, flushed, closed, loads, errors, checks;
static char status_text[64], pending[64], loaded;

static int present(const char *p);
static int start_file(const char *p, int flags);
static ssize_t read_file(int fd, char *data, int n);
static ssize_t store(int fd, const void *data, size_t n);
static int publish(const char *from, const char *to);
static int flush_file(int fd);
static int end_file(int fd);
static void *load(const char *p);
static int drop(const char *p);

#define aa_service_process() ((void)&aa_service_process, AA_SVC_NONE)
#define access(p,mode) present(p)
#define open(p,flags,...) start_file(p,flags)
#define read(fd,buf,n) read_file(fd,buf,n)
#define write(fd,buf,n) store(fd,buf,n)
#define rename(a,b) publish(a,b)
#define unlink(p) drop(p)
#define fsync(fd) flush_file(fd)
#define close(fd) end_file(fd)
#define sync() ((void)0)
#define pathmgr_unlink(p) (linked = 0)
#define pathmgr_symlink(p,q) (fault == LINK_FAIL ? -1 : (linked = 1, 0))
#define dlopen(p,flags) load(p)
#define dlsym(lib,name) NULL
#include "aa_loader.c"

static int present(const char *p)
{
    if (!strcmp(p, RT "slot-a/" MAIN)) return 0;
    if (!strcmp(p, RT "slot-b/" MAIN)) return second ? 0 : -1;
    if (!strcmp(p, RT "slot-a/" MARK)) return marked ? 0 : -1;
    if (!strcmp(p, RT "slot-a/" PROVEN)) return proven ? 0 : -1;
    return -1;
}
static int start_file(const char *p, int flags)
{
    if (flags == O_RDONLY) return guarded && !strcmp(p, SRM) ? 7 : -1;
    if (!strcmp(p, INFO ".tmp")) return 8;
    if (strcmp(p, RT "slot-a/" MARK) && strcmp(p, RT "slot-b/" MARK)) abort();
    if (!(flags & O_CREAT)) abort();
    ++attempts;
    if (fault == OPEN_FAIL) return -1;
    if (!strcmp(p, RT "slot-a/" MARK)) marked = 1;
    return 9;
}
static ssize_t read_file(int fd, char *data, int n)
{
    if (fd != 7 || n < 1) abort();
    data[0] = 'a';
    return 1;
}
static ssize_t store(int fd, const void *data, size_t n)
{
    if (fd != 8 || n >= sizeof pending) abort();
    memcpy(pending, data, n);
    pending[n] = 0;
    return (ssize_t)n;
}
static int publish(const char *from, const char *to)
{
    if (strcmp(from, INFO ".tmp") || strcmp(to, INFO)) abort();
    strcpy(status_text, pending);
    return 0;
}
static int flush_file(int fd)
{
    if (fd != 9) abort();
    ++flushed;
    return fault == FLUSH_FAIL ? -1 : 0;
}
static int end_file(int fd)
{
    if (fd == 7 || fd == 8) return 0;
    if (fd != 9) abort();
    ++closed;
    return fault == CLOSE_FAIL ? -1 : 0;
}
static int drop(const char *p)
{
    if (!strcmp(p, RT "slot-a/" MARK)) marked = 0;
    return 0;
}
static void *load(const char *p)
{
    if (!guarded && !proven && fault == NONE && (!flushed || !closed)) abort();
    ++loads;
    loaded = !strcmp(p, RT "slot-a/" MAIN) ? 'a' : !strcmp(p, RT "slot-b/" MAIN) ? 'b' : '?';
    return NULL; /* stop at dlopen, simulating a failed start */
}
static void run(enum fault f, int is_proven, int has_mark, int has_other)
{
    fault = f; proven = is_proven; marked = has_mark; second = has_other;
    linked = attempts = flushed = closed = loads = loaded = 0;
    status_text[0] = pending[0] = 0;
    pluginAppInfo.create(NULL, NULL, NULL, NULL);
}
static void check(const char *label, int ok)
{
    ++checks;
    printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++errors;
}
int main(void)
{
    run(NONE, 0, 0, 0);
    check("new slot gets a mark", attempts == 1 && marked && flushed == 1 && closed == 1);
    check("load attempted", loads == 1 && loaded == 'a' && linked);
    run(NONE, 0, marked, 0);
    check("failed start not retried", !loads && !attempts);
    run(OPEN_FAIL, 0, 0, 1);
    check("failed open stops this start", attempts == 1 && !loads && !closed && !flushed);
    check("no active link or running status", !linked && !strcmp(status_text, "running=none\nselected=a\n"));
    run(FLUSH_FAIL, 0, 0, 0);
    check("failed flush still closes, drops the mark", flushed == 1 && closed == 1 && !marked);
    check("failed flush stops this start", !loads && !linked);
    run(NONE, 0, marked, 0);
    check("next start tries the slot again", attempts == 1 && loads == 1 && loaded == 'a');
    run(CLOSE_FAIL, 0, 0, 0);
    check("failed close stops this start, drops the mark", closed == 1 && !marked && !loads && !linked);
    run(OPEN_FAIL, 1, 0, 0);
    check("proven slot needs no new mark", !attempts && loads == 1 && loaded == 'a');
    run(NONE, 0, 1, 1);
    check("marked slot falls back", attempts == 1 && loads == 1 && loaded == 'b');
    run(FLUSH_FAIL, 0, 1, 1);
    check("fallback also needs a mark", flushed == 1 && !loads && !linked);
    run(LINK_FAIL, 0, 0, 0);
    check("failed link does not mark slot", !attempts && !loads);
    guarded = 1;
    run(OPEN_FAIL, 0, 1, 0);
    check("SRM guard already picked and marked its slot", attempts == 1 && loads == 1 && loaded == 'a');
    printf("%d checks, %d failed\n", checks, errors);
    return errors != 0;
}
