/* Host regression test of nbt_decoder.c's volume popup: its two looks (nbt_volume_aa.h: Android Auto's, CarPlay's), day
 * and night, and the overlays under it whole again when it goes (vol_wipe / vol_restore / vol_blit).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra -Wno-unused-function -U_FORTIFY_SOURCE -fsanitize=address,undefined \
 *       -Wl,--wrap=access,--wrap=open,--wrap=fopen \
 *       -Isrc/android_auto/decoder/test_volume_stub -Isrc/android_auto/decoder/ffmpeg -Isrc/android_auto/decoder \
 *       src/android_auto/decoder/test_volume_host.c -lm -lpthread -ldl -o test_volume && ./test_volume
 *
 * --wrap: the decoder's own files (/fs/ram3/..., RT_DIR/...) are opened in a temporary folder instead, so the volume
 * lines, the phone's kind, day or night and the driving side come from the test.
 */
#define main decoder_main
#include "nbt_decoder.c"
#undef main

#include <dirent.h>

static int g_bad, g_n;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_bad;
        printf("FAIL %s\n", what);
    }
}

/* ---- the decoder's files in a temporary folder (--wrap) ---- */
static char g_root[64];

static const char* redirect(const char* path, char* buf, size_t n)
{
    static const char ram[] = "/fs/ram3/", rt[] = RT_DIR "/";
    if (g_root[0] && !strncmp(path, ram, sizeof(ram) - 1))
        snprintf(buf, n, "%s/ram3_%s", g_root, path + sizeof(ram) - 1);
    else if (g_root[0] && !strncmp(path, rt, sizeof(rt) - 1))
        snprintf(buf, n, "%s/rt_%s", g_root, path + sizeof(rt) - 1);
    else
        return path;
    return buf;
}

int __real_access(const char* path, int mode);
int __wrap_access(const char* path, int mode)
{
    char b[256];
    return __real_access(redirect(path, b, sizeof(b)), mode);
}

int __real_open(const char* path, int flags, ...);
int __wrap_open(const char* path, int flags, ...)
{
    char b[256];
    int mode = 0;
    if (flags & O_CREAT) {
        va_list a;
        va_start(a, flags);
        mode = va_arg(a, int);
        va_end(a);
    }
    return __real_open(redirect(path, b, sizeof(b)), flags, mode);
}

FILE* __real_fopen(const char* path, const char* mode);
FILE* __wrap_fopen(const char* path, const char* mode)
{
    char b[256];
    return __real_fopen(redirect(path, b, sizeof(b)), mode);
}

/* a file as the decoder names it: its text, or (0) none */
static void put_file(const char* path, const char* text)
{
    char b[256];
    const char* const p = redirect(path, b, sizeof(b));
    if (!text) {
        unlink(p);
        return;
    }
    FILE* f = __real_fopen(p, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* the temporary folder and its files away */
static void root_remove(void)
{
    DIR* d = opendir(g_root);
    struct dirent* e;
    char p[320];
    while (d && (e = readdir(d)) != 0)
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
            snprintf(p, sizeof(p), "%s/%s", g_root, e->d_name);
            unlink(p);
        }
    if (d)
        closedir(d);
    rmdir(g_root);
}

/* ---- say()'s lines (stdout), their time stripped ---- */
static char g_log[16384];
static int g_log_fd = -1;
static FILE* g_log_file;

static void log_begin(void)
{
    fflush(stdout);
    g_log_file = tmpfile();
    g_log_fd = dup(1);
    if (g_log_file && g_log_fd >= 0)
        dup2(fileno(g_log_file), 1);
}

static const char* log_end(void)
{
    g_log[0] = 0;
    fflush(stdout);
    if (g_log_fd >= 0) {
        dup2(g_log_fd, 1);
        close(g_log_fd);
        g_log_fd = -1;
    }
    if (!g_log_file)
        return g_log;
    rewind(g_log_file);
    char line[512];
    size_t used = 0;
    while (fgets(line, sizeof(line), g_log_file)) {
        const char* p = line;   /* "%5lld.%03lld " */
        while (*p == ' ' || (*p >= '0' && *p <= '9'))
            ++p;
        if (*p == '.' && p[1] && p[2] && p[3] && p[4] == ' ')
            p += 5;
        const size_t n = strlen(p);
        if (used + n + 1 < sizeof(g_log)) {
            memcpy(g_log + used, p, n + 1);
            used += n;
        }
    }
    fclose(g_log_file);
    g_log_file = 0;
    return g_log;
}

static uint8_t g_test_frame[1280 * 480];

static void reset_scene(int fw, int fh)
{
    memset(&g_sub, 0, sizeof(g_sub));
    memset(&g_vol, 0, sizeof(g_vol));
    memset(&g_panel, 0, sizeof(g_panel));
    memset(&g_fps, 0, sizeof(g_fps));
    memset(&g_notice, 0, sizeof(g_notice));
    memset(&g_lay, 0, sizeof(g_lay));
    memset(&g_win, 0, sizeof(g_win));
    memset(g_test_frame, 0, sizeof(g_test_frame));
    memset(g_fps_px, 0, sizeof(g_fps_px));
    g_notice_started = 0;
    g_vol_day = g_vol_palette = 0;
    g_carplay = 1;
    g_sub.fw = fw;
    g_sub.fh = fh;
    g_sub.frame = g_test_frame;
    g_win.shown = 1;
    g_lay.bar = CP_NAVBAR_W;
    g_vol.seq = 0;
    g_vol.read_at = 1000000000LL; /* drive vol_policy animations without touching /fs/ram3 */
}

static uint8_t box_pattern(int row, int col)
{
    return (uint8_t)(0xf0 | (1 + ((row * 7 + col) % 9)));
}

static uint8_t fps_pattern(int row, int col)
{
    return (uint8_t)(0xe0 | (10 + ((row * 5 + col) % 6)));
}

static void place_box(int x, int y, int w, int h)
{
    g_sub.x = x;
    g_sub.y = y;
    g_panel.w = w;
    g_panel.h = h;
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col)
            g_sub.last[row * w + col] = box_pattern(row, col);
    g_sub.box_in = 1;
    sub_put(x, y, w, h, g_sub.last);
}

static void place_fps(void)
{
    for (int row = 0; row < FPS_H; ++row)
        for (int col = 0; col < FPS_W; ++col)
            g_fps_px[row * FPS_W + col] = fps_pattern(row, col);
    g_sub.fps_in = 1;
    sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
}

static int box_intact(void)
{
    for (int row = 0; row < g_panel.h; ++row)
        for (int col = 0; col < g_panel.w; ++col) {
            const int fy = g_sub.y + row, fx = g_sub.x + col;
            if (g_sub.frame[(size_t)fy * g_sub.fw + fx] != g_sub.last[row * g_panel.w + col])
                return 0;
        }
    return 1;
}

static int fps_intact(void)
{
    const int fx0 = fps_x(), fy0 = fps_y();
    for (int row = 0; row < FPS_H; ++row)
        for (int col = 0; col < FPS_W; ++col)
            if (g_sub.frame[(size_t)(fy0 + row) * g_sub.fw + (fx0 + col)] != g_fps_px[row * FPS_W + col])
                return 0;
    return 1;
}

static int frame_matches_layers(int with_box, int with_fps, int with_notice)
{
    const int fx0 = fps_x(), fy0 = fps_y();
    for (int row = 0; row < g_sub.fh; ++row)
        for (int col = 0; col < g_sub.fw; ++col) {
            uint8_t expect = 0;
            if (with_box && row >= g_sub.y && row < g_sub.y + g_panel.h &&
                col >= g_sub.x && col < g_sub.x + g_panel.w)
                expect = g_sub.last[(row - g_sub.y) * g_panel.w + (col - g_sub.x)];
            if (with_fps && row >= fy0 && row < fy0 + FPS_H && col >= fx0 && col < fx0 + FPS_W)
                expect = g_fps_px[(row - fy0) * FPS_W + (col - fx0)];
            if (with_notice && row >= g_notice.y && row < g_notice.y + g_notice.h &&
                col >= g_notice.x && col < g_notice.x + g_notice.w) {
                const uint8_t np = g_notice.px[(row - g_notice.y) * g_notice.w + (col - g_notice.x)];
                if (np)
                    expect = np;
            }
            if (g_sub.frame[(size_t)row * g_sub.fw + col] != expect)
                return 0;
        }
    return 1;
}

static void start_popup(long long t0, int level)
{
    g_vol.level = level;
    g_vol.max = 100;
    g_vol.muted = 0;
    g_vol.type = 1;
    g_vol.disp_fill = vol_target() * 16;
    g_vol.fade = 1;
    g_vol.until = t0;
    vol_draw();
}

/* where the popup is now */
static int popup_x(void)
{
    struct vaa_geom g;
    vaa_place(&g);
    return g.x;
}

static void test_pill_restores_trip_box(void)
{
    reset_scene(1280, 480);
    const int px = popup_x();
    /* Place a trip box intersecting the top-left rounded corner and lower half of the pill. */
    place_box(px - 4, VAA_TOP - 2, 24, VAA_H + 10);

    const long long t0 = 1000;
    start_popup(t0, 62);
    /* Slide-in starts at VOL_Y_START (-24), clipping negative rows while touching top of box. */
    vol_policy(t0);
    check("pill slide-in starts off-top and active", g_sub.vol_in && g_vol.drawn_y == VOL_Y_START);

    /* Reach hold position at VAA_TOP. */
    vol_policy(t0 + VOL_IN_MS);
    check("pill reaches hold target", g_sub.vol_in && g_vol.fade == 2 && g_vol.drawn_y == VAA_TOP);
    /* Top-left corner of pill bounding box is transparent (0 in g_vol_px), so trip box shows through. */
    check("pill corner pixel is transparent", g_vol_px[0] == 0);
    check("pill transparent corner preserves trip box underneath",
          g_sub.frame[(size_t)VAA_TOP * g_sub.fw + px] ==
              box_pattern(VAA_TOP - g_sub.y, px - g_sub.x));
    /* Center of pill covers the trip box. */
    check("pill opaque interior draws over trip box",
          g_sub.frame[(size_t)(VAA_TOP + VAA_H / 2) * g_sub.fw + (px + 10)] ==
              g_vol_px[(VAA_H / 2) * VAA_W + 10]);

    /* Begin slide-out and step mid-retraction: bottom rows exposed again must be restored already. */
    const long long leave = t0 + VOL_IN_MS + VOL_SHOW_MS;
    vol_policy(leave);
    vol_policy(leave + 140);
    check("pill sliding out moves up", g_sub.vol_in && g_vol.fade == 3 && g_vol.drawn_y < VAA_TOP);
    const int exposed_row = VAA_TOP + VAA_H - 1;
    check("trip box row uncovered during slide-out is restored immediately",
          g_sub.frame[(size_t)exposed_row * g_sub.fw + (px + 6)] ==
              box_pattern(exposed_row - g_sub.y, (px + 6) - g_sub.x));

    /* Finish dismissal. */
    vol_policy(leave + VOL_OUT_MS);
    check("pill dismissed cleanly", !g_sub.vol_in && g_vol.fade == 0);
    check("trip box restored pixel-exact after pill dismissal", frame_matches_layers(1, 0, 0));
}

static void test_pill_restores_fps_in_split_screen(void)
{
    /* In 800x480 split screen with 140 px CarPlay bar, FPS (x=152..384, y=12..46) overlaps the pill (x=298..642, y=14..70). */
    reset_scene(800, 480);
    check("split-screen FPS and pill genuinely overlap", fps_x() + FPS_W > popup_x() && fps_y() < VAA_TOP + VAA_H);
    place_fps();

    const long long t0 = 2000;
    start_popup(t0, 40);
    vol_policy(t0);
    vol_policy(t0 + VOL_IN_MS / 2);
    vol_policy(t0 + VOL_IN_MS);
    vol_policy(t0 + VOL_IN_MS + VOL_SHOW_MS);
    vol_policy(t0 + VOL_IN_MS + VOL_SHOW_MS + VOL_OUT_MS);
    check("pill dismissed in split screen", !g_sub.vol_in);
    check("split-screen FPS restored pixel-exact after pill", fps_intact() && frame_matches_layers(0, 1, 0));
}

static void test_both_layers_and_mid_animation_clear(void)
{
    reset_scene(800, 480);
    place_box(popup_x() + VAA_W - 20, VAA_TOP + 10, 32, 40);
    place_fps();

    const long long t0 = 3000;
    start_popup(t0, 80);
    vol_policy(t0 + VOL_IN_MS);
    check("pill active over both layers", g_sub.vol_in);
    /* layout_poll calls vol_clear() mid-hold. */
    vol_clear();
    check("mid-animation vol_clear restores both box and FPS",
          !g_sub.vol_in && box_intact() && fps_intact() && frame_matches_layers(1, 1, 0));

    /* Calling vol_clear() again while inactive must not force an unnecessary upload. */
    g_sub.upload = 0;
    vol_clear();
    check("vol_clear while inactive does not dirty upload", g_sub.upload == 0);
}

static void test_notice_stays_on_top_across_vol_clear(void)
{
    reset_scene(1280, 480);
    const int px = popup_x();
    place_box(px + 20, VAA_TOP + 4, 40, 40);

    static uint8_t notice_buf[24 * 16];
    g_notice.x = px + 30;
    g_notice.y = VAA_TOP + 10;
    g_notice.w = 24;
    g_notice.h = 16;
    g_notice.px = notice_buf;
    for (int i = 0; i < g_notice.w * g_notice.h; ++i)
        g_notice.px[i] = 0xf0; /* opaque notice text/panel marker */
    g_notice.px[0] = 0;        /* transparent notice corner */
    g_sub.notice_in = 1;
    g_notice_started = 1;
    notice_on_top();

    const long long t0 = 4000;
    start_popup(t0, 50);
    vol_policy(t0 + VOL_IN_MS);
    check("notice pixel stays on top of pill",
          g_sub.frame[(size_t)(g_notice.y + 4) * g_sub.fw + (g_notice.x + 4)] == 0xf0);

    /* Direct vol_clear() (as from layout_poll) restores box and keeps notice on top. */
    vol_clear();
    check("vol_clear restores box under notice and keeps notice on top", frame_matches_layers(1, 0, 1));

    /* vol_put_rect with alpha15 <= 0 also wipes cleanly and keeps notice on top. */
    vol_put_rect(px, VAA_TOP, VAA_W, VAA_H, g_vol_px, 15);
    notice_on_top();
    vol_put_rect(px, VAA_TOP, VAA_W, VAA_H, g_vol_px, 0);
    check("vol_put_rect alpha=0 restores box and keeps notice on top", !g_sub.vol_in && frame_matches_layers(1, 0, 1));
}

/* ---- Android Auto's look ---- */

/* the scene of an Android Auto session */
static void aa_scene(int fw, int right)
{
    reset_scene(fw, 480);
    g_carplay = 0;
    g_notice_colour = 0;
    g_lay.bar = AA_NAVBAR_W;
    g_lay.right = right;
    g_vol.read_at = 0;
    put_file(STATE_FILE, "state=running\nkind=android\n");
    put_file("/fs/ram3/nbt-aa-drive-side", right ? "right\n" : 0);
    put_file(RT_DIR "/decoder.cpbar", 0);
    put_file(RT_DIR "/decoder.aabar", 0);
    put_file(VOL_FILE, 0);
    put_file(NBT_DAY_NIGHT_SCHEME, 0);   /* no day or night known: the dark colours */
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, 0);
}

/* policy steps every 20 ms from now to until (the volume file read at the first) */
static long long run_to(long long now, long long until)
{
    g_vol.read_at = 0;
    for (; now < until; now += 20)
        vol_policy(now);
    vol_policy(until);
    return until;
}

/* Android Auto's look's bytes with its shadow around the pill, at its widest */
enum { AA_BYTES = VAA_OUT_W * VAA_OUT_H };

/* how many pixels of the frame's rectangle (the pill and its shadow) differ from the look drawn by itself at hx */
static int aa_frame_diff(const struct vaa_geom* g, int hx, int muted, int type)
{
    static uint8_t ref[AA_BYTES];
    vaa_base(g, muted, type, ref);
    if (g->carplay && !muted)
        vaa_percent(g, (g_vol.level * 100 + g_vol.max / 2) / g_vol.max, ref);
    vaa_bar_at(g, hx, ref);
    int bad = 0;
    const int left = vaa_left(g), top = vaa_top(g);
    for (int row = -top; row < vaa_out_h(g) - top; ++row)
        for (int col = -left; col < vaa_out_w(g) - left; ++col) {
            const uint8_t p = ref[vaa_at(g, col, row)];
            if (g->x + col < 0 || g->x + col >= g_sub.fw) {   /* cut there */
                bad += p != 0;
                continue;
            }
            const uint8_t f = g_sub.frame[(size_t)(g->y + row) * g_sub.fw + g->x + col];
            bad += p ? f != p : 0;
        }
    return bad;
}

/* the pill's own pixels in the entry index (alpha above 2; at night the shadow's few pixels in the panel's entry too) */
static int count_index(const uint8_t* px, int n, int index)
{
    int c = 0;
    for (int i = 0; i < n; ++i)
        c += (px[i] >> 4) > 2 && (px[i] & 15) == index;
    return c;
}

/* drawn at its place beside the bar, the pixels as nbt_volume_aa.h draws them, through the pill's life */
static void test_aa_drawn_where_expected(void)
{
    for (int right = 0; right < 2; ++right) {
        aa_scene(1280, right);
        struct vaa_geom g;
        vaa_place(&g);   /* centred beside the bar, VAA_SHIFT toward it */
        const int x = right ? (1280 - AA_NAVBAR_W - VAA_W) / 2 + VAA_SHIFT
                            : AA_NAVBAR_W + (1280 - AA_NAVBAR_W - VAA_W) / 2 - VAA_SHIFT;
        log_begin();
        put_file(VOL_FILE, "1 14 40 0 1\n");
        vol_policy(1000);
        const char* log = log_end();
        check("Android Auto's look: the volume line said as before", !strcmp(log, "volume: 14 of 40\n"));
        check("Android Auto's look slides in from above", g_sub.vol_in && g_vol.fade == 1 &&
                                                             g_vol.drawn_y == VOL_Y_START - VAA_PAD_TOP &&
                                                             g_vol.drawn_w == VAA_OUT_W && g_vol.drawn_h == VAA_OUT_H);
        run_to(1000, 1000 + VOL_IN_MS);
        check(right ? "Android Auto's look held at the top, right-hand drive" : "Android Auto's look held at the top",
              g_vol.fade == 2 && g_vol.drawn_x == x - VAA_PAD_LEFT && g.x == x &&
                  g_vol.drawn_y == VAA_TOP - VAA_PAD_TOP && g_vol.last_alpha == 15);
        check("Android Auto's look: its pixels as nbt_volume_aa.h draws them",
              aa_frame_diff(&g, vaa_handle(&g, 14, 40), 0, 1) == 0);
        check("Android Auto's look and its shadow: clear of the frame rate box",
              fps_x() + FPS_W <= g_vol.drawn_x || g_vol.drawn_x + g_vol.drawn_w <= fps_x() ||
                  fps_y() + FPS_H <= g_vol.drawn_y);
        /* a step up: the handle eases to its new column */
        put_file(VOL_FILE, "2 30 40 0 1\n");
        run_to(1300, 1700);
        check("Android Auto's look: the handle eased to the new level",
              g_vol.disp_fill >> 4 == vaa_handle(&g, 30, 40) && aa_frame_diff(&g, vaa_handle(&g, 30, 40), 0, 1) == 0);
        run_to(1700, 1700 + VOL_SHOW_MS + VOL_OUT_MS + 40);
        check("Android Auto's look gone after the hold and the slide out", !g_sub.vol_in && g_vol.fade == 0 &&
                                                                              frame_matches_layers(0, 0, 0));
    }
}

/* the wider look over the trip box and the frame rate box: everything under it whole again when it leaves */
static void test_aa_restores_box_and_fps(void)
{
    aa_scene(1280, 0);
    struct vaa_geom g;
    vaa_place(&g);
    /* a box under its left end (taller than the pill: rows it does not cover too) */
    place_box(g.x + 2, VAA_TOP + 20, 40, 60);
    put_file(VOL_FILE, "1 20 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    const int bx = g.x + 6, by = VAA_TOP + VAA_H / 2;
    check("Android Auto's look covers the box", g_sub.frame[(size_t)by * 1280 + bx] != box_pattern(by - g_sub.y, bx - g_sub.x) &&
                                                  g_sub.frame[(size_t)by * 1280 + bx] != 0);
    const long long leave = 1000 + VOL_IN_MS + VOL_SHOW_MS;
    run_to(1000 + VOL_IN_MS, leave + 140);
    const int row = VAA_TOP + VAA_H - 1;
    check("Android Auto's look sliding out: the box's uncovered rows back at once",
          g_vol.fade == 3 && g_sub.frame[(size_t)row * 1280 + bx] == box_pattern(row - g_sub.y, bx - g_sub.x));
    run_to(leave + 140, leave + VOL_OUT_MS + 20);
    check("Android Auto's look gone: the box pixel-exact", !g_sub.vol_in && frame_matches_layers(1, 0, 0));

    /* split screen, 800 wide: it meets the frame rate box */
    aa_scene(800, 0);
    vaa_place(&g);
    place_fps();
    check("800 wide: Android Auto's look and the frame rate box overlap", fps_x() + FPS_W > g.x && g.w == VAA_W);
    put_file(VOL_FILE, "1 33 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS + 60);
    check("800 wide: Android Auto's look over the frame rate box", g_sub.vol_in && !fps_intact());
    vol_clear();
    check("800 wide: vol_clear puts the frame rate box back", !g_sub.vol_in && frame_matches_layers(0, 1, 0));
    put_file(VOL_FILE, "2 34 40 0 1\n");
    run_to(2000, 2000 + VOL_IN_MS + VOL_SHOW_MS + VOL_OUT_MS + 40);
    check("800 wide: gone after its life, the frame rate box whole", !g_sub.vol_in && frame_matches_layers(0, 1, 0));
}

/* a step while it leaves brings it back down (the pill's reversal), then it holds again */
static void test_aa_reversal(void)
{
    aa_scene(1280, 0);
    put_file(VOL_FILE, "1 10 40 0 1\n");
    const long long leave = 1000 + VOL_IN_MS + VOL_SHOW_MS;
    run_to(1000, leave + 120);
    check("Android Auto's look leaving", g_vol.fade == 3 && g_vol.drawn_y < VAA_TOP - VAA_PAD_TOP && g_sub.vol_in);
    put_file(VOL_FILE, "2 11 40 0 1\n");
    g_vol.read_at = 0;
    vol_policy(leave + 140);
    check("a step while it leaves: it comes back (sliding in from where it was)",
          g_vol.fade == 1 && g_sub.vol_in && g_vol.last_alpha > 0 && g_vol.until > leave);
    run_to(leave + 140, leave + 140 + VOL_IN_MS);
    check("and holds again at the top", g_vol.fade == 2 && g_vol.drawn_y == VAA_TOP - VAA_PAD_TOP && g_vol.last_alpha == 15);
}

/* mute and the call: the icon changes, muted the handle at the start (nothing filled) */
static void test_aa_mute_and_call(void)
{
    aa_scene(1280, 0);
    struct vaa_geom g;
    vaa_place(&g);
    const int n = vaa_out_w(&g) * vaa_out_h(&g);
    static uint8_t plain[AA_BYTES], muted[AA_BYTES], call[AA_BYTES], call_muted[AA_BYTES];
    g_vol.level = 20;
    g_vol.max = 40;
    g_vol.type = 1;
    g_vol.disp_fill = vol_target() * 16;
    vol_draw();
    memcpy(plain, g_vol_px, (size_t)n);
    put_file(VOL_FILE, "1 20 40 1 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    memcpy(muted, g_vol_px, (size_t)n);
    check("muted: the handle at the start", g_vol.disp_fill == 0 && aa_frame_diff(&g, 0, 1, 1) == 0);
    check("muted: nothing filled, only the stop dot light blue", count_index(muted, n, VAA_ACTIVE) > 0 &&
                                                                    count_index(muted, n, VAA_ACTIVE) < 20 &&
                                                                    count_index(plain, n, VAA_ACTIVE) > 500);
    put_file(VOL_FILE, "2 20 40 0 2\n");
    run_to(1300, 1700);
    memcpy(call, g_vol_px, (size_t)n);
    check("the call: the handle at its level, a handset", aa_frame_diff(&g, vaa_handle(&g, 20, 40), 0, 2) == 0);
    put_file(VOL_FILE, "3 20 40 1 2\n");
    run_to(1700, 2100);
    memcpy(call_muted, g_vol_px, (size_t)n);
    int icon_differs[4] = {0, 0, 0, 0};
    const uint8_t* const v[4] = {plain, muted, call, call_muted};
    for (int k = 1; k < 4; ++k)
        for (int row = g.icon_y; row < g.icon_y + VAA_ICON; ++row)
            for (int col = g.icon_x; col < g.icon_x + VAA_ICON; ++col)
                icon_differs[k] += v[k][vaa_at(&g, col, row)] != v[k - 1][vaa_at(&g, col, row)];
    check("the four icons differ (speaker, crossed out, handset, crossed out)",
          icon_differs[1] > 10 && icon_differs[2] > 10 && icon_differs[3] > 10);
}

/* a palette entry as the screen shows it: (Y, Cr, Cb) to R, G, B (BT.601 video range), red and blue swapped */
static void screen_rgb(const uint8_t* e, int out[3])
{
    const double ly = 1.164 * (e[0] - 16);
    const double r = ly + 1.596 * (e[1] - 128), g = ly - 0.391 * (e[2] - 128) - 0.813 * (e[1] - 128),
                 b = ly + 2.018 * (e[2] - 128);
    out[0] = (int)b;
    out[1] = (int)g;
    out[2] = (int)r;
}

static int near_rgb(const int a[3], const unsigned char* b, int tol)
{
    return abs(a[0] - b[0]) <= tol && abs(a[1] - b[1]) <= tol && abs(a[2] - b[2]) <= tol;
}

/* the popup's colours of a phone and a day or night as the screen gets them, every other entry as without the popup */
static int palette_ok(const uint8_t* sent, const uint8_t* hidden, int carplay, int light)
{
    int ok = !memcmp(sent, hidden, 3 * VOL_DARK);
    for (int k = 0; k < 6; ++k) {
        int rgb[3];
        screen_rgb(sent + 3 * (VOL_DARK + k), rgb);
        ok &= near_rgb(rgb, vaa_rgb[carplay][light][k], 4);
        for (int c = 0; c < 3; ++c)
            ok &= rgb[c] >= -1 && rgb[c] <= 255;   /* the unit does not clamp: no channel past the ends */
    }
    return ok;
}

static void test_palettes(void)
{
    static const int used[5] = {VAA_PANEL, VAA_GREY, VAA_ACTIVE, VAA_TRACK, VAA_WHITE};
    uint8_t hidden[48], pal[48];
    reset_scene(1280, 480);
    for (int colour = 0; colour < 3; ++colour)
        for (int look = 0; look < 3; ++look) {   /* CarPlay's has one set of colours */
            char name[80];
            struct vaa_geom g = {0};
            g_notice_colour = colour;
            g_vol_palette = 0;
            sub_palette_make(hidden);
            g_carplay = g.carplay = look >> 1;
            g_vol_day = g.light = look & 1;
            g_vol_palette = 1 + look;
            sub_palette_make(pal);
            snprintf(name, sizeof(name), "palette: %s, %s, notice colour %d", g.carplay ? "CarPlay" : "Android Auto",
                     g.light ? "day" : "night", colour);
            check(name, palette_ok(pal, hidden, g.carplay, g.light));
            int bright_ok = 1;   /* vaa_edge's brightnesses: the screen's (luma of the colours it shows) */
            for (int k = 0; k < 5; ++k) {
                int rgb[3];
                screen_rgb(pal + 3 * used[k], rgb);
                bright_ok &= abs((299 * rgb[0] + 587 * rgb[1] + 114 * rgb[2]) / 1000 - vaa_bright(&g, used[k])) <= 4;
            }
            check("vaa_bright: the screen's brightness of each entry", bright_ok);
            const int panel = vaa_bright(&g, VAA_PANEL), grey = vaa_bright(&g, VAA_GREY), icon = vaa_bright(&g, VAA_WHITE);
            check("the grey between the panel and the icon (the icon's soft edge)", (grey - panel) * (grey - icon) < 0);
        }
    uint8_t dark[3];
    sub_ycrcb(g_vol_rgb[0][0], g_vol_rgb[0][1], g_vol_rgb[0][2], dark);
    check("without the popup: the notice's own panel", !memcmp(hidden + 3 * VOL_DARK, dark, 3));
    g_notice_colour = 0;
}

/* ---- Android Auto's look in the car's day: its light colours ---- */

/* the car's subpicture as far as the palette goes: slot NV_SUB_PALETTE of a fake object keeps what it was sent */
static uint8_t g_sent[48];
static int g_sends;
static int fake_sub_palette(void* nv, void* stream, const uint8_t* palette)
{
    (void)nv;
    (void)stream;
    memcpy(g_sent, palette, sizeof(g_sent));
    ++g_sends;
    return 0;
}
static void* g_fake_vtable[32];
static void* g_fake_nv = g_fake_vtable;
static int g_fake_stream;

static void fake_car(int on)
{
    g_fake_vtable[NV_SUB_PALETTE] = (void*)fake_sub_palette;
    g_car.nv = on ? (void*)&g_fake_nv : 0;
    g_car.stream = on ? (void*)&g_fake_stream : 0;
    g_sends = 0;
}

/* as panel_policy does it: the popup's round, then the palette follows */
static long long run_synced(long long now, long long until)
{
    g_vol.read_at = 0;
    for (; now < until; now += 20) {
        vol_policy(now);
        vol_palette_sync();
    }
    vol_policy(until);
    vol_palette_sync();
    return until;
}

/* one appearance from now: its colours' state while it holds, then gone; light: the light colours expected */
static long long aa_appearance(long long now, int seq, int light, const uint8_t* hidden, const char* what)
{
    char line[40], name[160];
    snprintf(line, sizeof(line), "%d 22 40 0 1\n", seq);
    put_file(VOL_FILE, line);
    g_sends = 0;
    now = run_synced(now, now + VOL_IN_MS);
    struct vaa_geom g;
    vaa_place(&g);
    snprintf(name, sizeof(name), "%s: %s while it holds", what, light ? "light colours" : "dark colours");
    check(name, g_sub.vol_in && g_vol_day == light && g_vol_palette == 1 + light && g.light == light && g_sends == 1 &&
                    aa_frame_diff(&g, vaa_handle(&g, 22, 40), 0, 1) == 0 && palette_ok(g_sent, hidden, 0, light));
    now = run_synced(now, now + VOL_SHOW_MS + VOL_OUT_MS + 40);
    snprintf(name, sizeof(name), "%s: gone, the other overlays' palette again", what);
    check(name, !g_sub.vol_in && !g_vol_palette && g_sends == 2 && !memcmp(g_sent, hidden, 48));
    return now;
}

static void test_aa_light(void)
{
    aa_scene(1280, 0);
    place_fps();
    fake_car(1);
    uint8_t hidden[48];
    sub_palette_make(hidden);
    put_file(NBT_DAY_NIGHT_SCHEME, "day\n");
    long long now = aa_appearance(1000, 1, 1, hidden, "Color scheme day");
    check("day: the frame rate box whole after it", frame_matches_layers(0, 1, 0));
    /* day -> night -> day: the colours of each appearance from the car as it comes in */
    put_file(NBT_DAY_NIGHT_SCHEME, "night\n");
    now = aa_appearance(now + 500, 2, 0, hidden, "Color scheme night");
    put_file(NBT_DAY_NIGHT_SCHEME, "day\n");
    now = aa_appearance(now + 500, 3, 1, hidden, "day again");
    /* Automatic: the headlights decide; unknown is the dark look */
    put_file(NBT_DAY_NIGHT_SCHEME, 0);
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, "{\"headlights\":0}");
    now = aa_appearance(now + 500, 4, 1, hidden, "Automatic, headlights off");
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, "{\"headlights\":1}");
    now = aa_appearance(now + 500, 5, 0, hidden, "Automatic, headlights on");
    /* the ignition off at night: the lights go, what the phone is told (nbt-aa-night) stays at night */
    put_file("/fs/ram3/nbt-aa-headlights", "{\"headlights\":0}");
    put_file("/fs/ram3/nbt-aa-night", "{\"headlights\":1}");
    now = aa_appearance(now + 500, 14, 0, hidden, "the ignition took the lights at night");
    put_file("/fs/ram3/nbt-aa-headlights", 0);
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, 0);
    now = aa_appearance(now + 500, 6, 0, hidden, "no file: unknown");
    put_file(NBT_DAY_NIGHT_SCHEME, "auto\n");
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, "{\"headlights\":x}");
    now = aa_appearance(now + 500, 7, 0, hidden, "no answer: unknown");
    put_file(NBT_DAY_NIGHT_HEADLIGHTS, 0);
    put_file(NBT_DAY_NIGHT_SCHEME, "");
    now = aa_appearance(now + 500, 8, 0, hidden, "an empty scheme, no headlights: unknown");

    /* read as it comes in, not while it is up: night meanwhile, it stays light; a step while it leaves keeps them */
    put_file(NBT_DAY_NIGHT_SCHEME, "day\n");
    put_file(VOL_FILE, "9 10 40 0 1\n");
    now = run_synced(now + 500, now + 500 + VOL_IN_MS);
    put_file(NBT_DAY_NIGHT_SCHEME, "night\n");
    put_file(VOL_FILE, "10 12 40 0 1\n");
    now = run_synced(now, now + 400);
    check("night while it is up: still light", g_sub.vol_in && g_vol_day && palette_ok(g_sent, hidden, 0, 1));
    now = run_synced(now, now + VOL_SHOW_MS - 300);   /* 100 ms into the slide out */
    check("leaving", g_vol.fade == 3 && g_sub.vol_in);
    put_file(VOL_FILE, "11 14 40 0 1\n");
    now = run_synced(now, now + 40);
    check("a step while it leaves: back, still light", g_vol.fade != 3 && g_sub.vol_in && g_vol_palette == 2);

    /* the phone becomes CarPlay while it is up in day: out, then CarPlay's own colours, the same by day */
    put_file(STATE_FILE, "state=running\nkind=carplay\n");
    g_sends = 0;
    layout_poll();
    vol_palette_sync();
    check("CarPlay now: out, the other overlays' palette sent once",
          !g_sub.vol_in && !g_vol_palette && g_sends == 1 && !memcmp(g_sent, hidden, 48));
    put_file(NBT_DAY_NIGHT_SCHEME, "day\n");
    put_file(VOL_FILE, "12 16 40 0 1\n");
    now = run_synced(now, now + VOL_IN_MS);
    check("CarPlay in day: its one set of colours", g_sub.vol_in && g_vol_palette == 3 && g_sends == 2 &&
                                                        palette_ok(g_sent, hidden, 1, 0));
    now = run_synced(now, now + VOL_SHOW_MS + VOL_OUT_MS + 40);

    /* gone another way while light (vol_clear): the next round gives the entries back */
    put_file(STATE_FILE, "state=running\nkind=android\n");
    layout_poll();
    put_file(NBT_DAY_NIGHT_SCHEME, "day\n");
    put_file(VOL_FILE, "13 18 40 0 1\n");
    now = run_synced(now + 500, now + 500 + VOL_IN_MS);
    check("light again", g_vol_palette == 2 && palette_ok(g_sent, hidden, 0, 1));
    vol_clear();
    vol_palette_sync();
    check("cleared: the other overlays' palette back", !g_vol_palette && !memcmp(g_sent, hidden, 48));
    fake_car(0);
}

/* the light look: the same shape as the dark one, its parts all there */
static void test_aa_light_shape(void)
{
    struct vaa_geom g;
    vaa_layout(1280, 480, 110, 1280, 0, &g);
    g.light = 1;
    static uint8_t a[AA_BYTES], b[AA_BYTES];
    vaa_base(&g, 0, 1, a);
    vaa_bar_at(&g, vaa_travel(&g) / 2, a);
    g.light = 0;
    vaa_base(&g, 0, 1, b);
    vaa_bar_at(&g, vaa_travel(&g) / 2, b);
    const int n = vaa_out_w(&g) * vaa_out_h(&g);
    int same_alpha = 1;
    for (int row = 0; row < g.h; ++row)
        for (int col = 0; col < g.w; ++col)
            same_alpha &= vaa_pill(&g, col, row) < 3 || (a[vaa_at(&g, col, row)] >> 4) == (b[vaa_at(&g, col, row)] >> 4);
    check("light: the pill's shape (opacities) as in the dark look (the shadow around it differs by look on purpose)", same_alpha);
    check("light: panel, track, fill and icon all there", count_index(a, n, VAA_PANEL) > 10000 &&
                                                             count_index(a, n, VAA_TRACK) > 500 &&
                                                             count_index(a, n, VAA_ACTIVE) > 500 &&
                                                             count_index(a, n, VAA_WHITE) > 100);
}

/* the phone changes while the popup is up: it goes (no stale picture of the other look), the boxes whole */
static void test_aa_kind_flip_while_up(void)
{
    /* the same bar width for both phones: layout_poll has nothing to move, the look still changes */
    aa_scene(1280, 0);
    put_file(RT_DIR "/decoder.cpbar", "110\n");
    struct vaa_geom g;
    vaa_place(&g);
    place_box(g.x + 2, VAA_TOP + 20, 30, 60);
    place_fps();
    put_file(VOL_FILE, "1 25 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    check("before: Android Auto's look up", g_sub.vol_in && g_vol.drawn_w == VAA_OUT_W);
    put_file(STATE_FILE, "state=running\nkind=carplay\n");
    log_begin();
    layout_poll();
    const char* log = log_end();
    check("CarPlay now: the popup out, box and frame rate box whole, the overlays not moved",
          !g_sub.vol_in && g_carplay && frame_matches_layers(1, 1, 0) && g_lay.bar == 110 && !strstr(log, "overlays:"));
    put_file(VOL_FILE, "2 26 40 0 1\n");
    run_to(1300, 1300 + VOL_IN_MS);
    vaa_place(&g);
    check("the next step: CarPlay's look at its place", g_sub.vol_in && g.carplay && g_vol.drawn_x == g.x &&
                                                            g_vol.drawn_y == VAA_TOP);

    /* the bars differ (110 / 140): the look goes, then the overlays move */
    aa_scene(1280, 0);
    place_fps();
    put_file(VOL_FILE, "1 25 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    put_file(STATE_FILE, "state=running\nkind=carplay\n");
    layout_poll();
    check("CarPlay with its wider bar: the popup out, the frame rate box at its new place",
          !g_sub.vol_in && g_lay.bar == CP_NAVBAR_W && frame_matches_layers(0, 1, 0));
    /* and back to Android Auto while it holds */
    put_file(VOL_FILE, "2 26 40 0 1\n");
    run_to(1300, 1300 + VOL_IN_MS);
    put_file(STATE_FILE, "state=running\nkind=android\n");
    layout_poll();
    check("Android Auto again: the popup out, the frame rate box whole", !g_sub.vol_in && !g_carplay &&
                                                                             frame_matches_layers(0, 1, 0));
    put_file(VOL_FILE, "3 27 40 0 1\n");
    run_to(1600, 1600 + VOL_IN_MS);
    vaa_place(&g);
    check("the next step: Android Auto's look", g_sub.vol_in && g_vol.drawn_w == VAA_OUT_W &&
                                                    g_vol.drawn_x == g.x - VAA_PAD_LEFT &&
                                                    aa_frame_diff(&g, vaa_handle(&g, 27, 40), 0, 1) == 0);
    g_carplay = 1;
}

/* the driving side changes while it holds: drawn again at its new place */
static void test_aa_moves_with_the_bar(void)
{
    aa_scene(1280, 0);
    place_fps();
    put_file(VOL_FILE, "1 25 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    put_file("/fs/ram3/nbt-aa-drive-side", "right\n");
    layout_poll();
    struct vaa_geom g;
    vaa_place(&g);
    check("right-hand drive now: Android Auto's look at its new place", g_sub.vol_in && g_lay.right &&
                                                                         g_vol.drawn_x == g.x - VAA_PAD_LEFT &&
                                                                         g.x == 413 + VAA_SHIFT &&
                                                                         aa_frame_diff(&g, vaa_handle(&g, 25, 40), 0, 1) == 0);
    run_to(1300, 1300 + VOL_SHOW_MS + VOL_OUT_MS + 40);
    check("and gone after its life, the frame rate box whole", !g_sub.vol_in && frame_matches_layers(0, 1, 0));
    g_carplay = 1;
}

/* CarPlay's centred in the columns beside the bar, Android Auto's VAA_SHIFT from there toward the bar's side: both driving
 * sides, both phones' bars, no bar, full width and split screen; where the columns are only as wide as the popup, the
 * shift stops at the bar */
static void test_places(void)
{
    static const int widths[2] = {1280, 800}, bars[3] = {AA_NAVBAR_W, CP_NAVBAR_W, 0};
    int same = 0, cases = 0;
    reset_scene(1280, 480);
    for (int w = 0; w < 2; ++w)
        for (int r = 0; r < 2; ++r)
            for (int b = 0; b < 3; ++b) {
                const int mid = (widths[w] + (r ? -bars[b] : bars[b]) - VAA_W) / 2;
                g_sub.fw = widths[w];
                g_lay.right = r;
                g_lay.bar = bars[b];
                g_carplay = 0;
                const int ax = popup_x();
                g_carplay = 1;
                same += popup_x() == mid && ax == mid + (r ? VAA_SHIFT : -VAA_SHIFT);
                ++cases;
            }
    check("both looks at their place in all 12 layouts", same == cases && cases == 12 && VAA_SHIFT == 11);
    g_carplay = 0;
    g_sub.fw = AA_NAVBAR_W + VAA_W;   /* the columns beside the bar exactly as wide as the popup */
    g_lay.bar = AA_NAVBAR_W;
    g_lay.right = 0;
    const int left_x = popup_x();
    g_lay.right = 1;
    check("no room to shift: it stays beside the bar", left_x == AA_NAVBAR_W && popup_x() == 0);
    g_carplay = 1;
}

/* ---- CarPlay's look ---- */
static void test_carplay(void)
{
    static const struct { int level, max, muted, type, waves, day; } c[] = {
        {0, 40, 0, 1, 0, 0}, {1, 40, 0, 1, 1, 0}, {20, 40, 0, 1, 2, 1}, {30, 40, 0, 1, 3, 0}, {40, 40, 0, 1, 3, 1},
        {20, 40, 1, 1, 0, 0}, {20, 40, 0, 2, 2, 1}};
    aa_scene(1280, 0);
    g_carplay = 1;
    g_lay.bar = CP_NAVBAR_W;
    place_fps();
    long long now = 1000;
    for (int i = 0; i < (int)(sizeof(c) / sizeof(c[0])); ++i) {
        char line[40], name[120];
        struct vaa_geom g;
        put_file(NBT_DAY_NIGHT_SCHEME, c[i].day ? "day\n" : "night\n");
        snprintf(line, sizeof(line), "%d %d %d %d %d\n", i + 1, c[i].level, c[i].max, c[i].muted, c[i].type);
        put_file(VOL_FILE, line);
        now = run_to(now, now + VOL_IN_MS);
        vaa_place(&g);
        g.waves = c[i].waves;
        const int fill = c[i].muted ? 0 : (g.track_w * c[i].level + c[i].max / 2) / c[i].max;
        snprintf(name, sizeof(name), "CarPlay's look: %d of %d%s, type %d, %s", c[i].level, c[i].max,
                 c[i].muted ? " muted" : "", c[i].type, c[i].day ? "day" : "night");
        check(name, g.carplay && !g.light && g_vol.fade == 2 && g_vol.drawn_x == 538 && g_vol.drawn_y == VAA_TOP &&
                        g_vol.disp_fill == fill * 16 && aa_frame_diff(&g, fill, c[i].muted, c[i].type) == 0);
        /* the pill is the bar: between the icon and the number white up to the level, then the see-through panel */
        int row_ok = 1, number = 0;
        for (int col = g.icon_x + VAA_ICON; col < 260; ++col)
            row_ok &= g_vol_px[(VAA_H / 2) * g.w + col] == (col < fill ? VAA_SOLID | VAA_WHITE : VAA_TWO_THIRDS | VAA_PANEL);
        check("CarPlay's bar: white up to the level", row_ok);
        for (int row = 12; row < VAA_H - 12; ++row)   /* the number, in the other colour than what is behind it */
            for (int col = 260; col < g.w - 16; ++col)
                number += g_vol_px[row * g.w + col] == (VAA_SOLID | (col < fill ? VAA_PANEL : VAA_WHITE));
        check("CarPlay's number: there, dark on the white, none when muted", c[i].muted ? !number : number > 60);
        now = run_to(now, now + VOL_SHOW_MS + VOL_OUT_MS + 40);
        check("CarPlay's look gone, the frame rate box whole", !g_sub.vol_in && frame_matches_layers(0, 1, 0));
    }
    /* the six icons: no wave, one, two, three, crossed out, the handset */
    static uint8_t px[6][VAA_W * VAA_H];
    struct vaa_geom g;
    vaa_layout(1280, 480, CP_NAVBAR_W, 1280, 1, &g);
    for (int k = 0; k < 6; ++k) {
        g.waves = k < 4 ? k : 0;
        vaa_base(&g, k == 4, k == 5 ? 2 : 1, px[k]);
        for (int j = 0; j < k; ++j)
            check("CarPlay's icons all differ", memcmp(px[j], px[k], sizeof(px[k])) != 0);
    }
}

/* nbt_volume_aa.h by itself */
static void test_aa_pure(void)
{
    struct vaa_geom g;
    check("layout: 344 wide, centred beside a 110 px bar on the left",
          vaa_layout(1280, 480, 110, 1280, 0, &g) && VAA_W == 344 && g.x == 523 && g.y == VAA_TOP && g.w == VAA_W &&
              g.h == VAA_H && g.track_w == VAA_W - VAA_TRACK_X - VAA_TRACK_RIGHT &&
              g.track_y == (VAA_H - VAA_TRACK_H) / 2);
    check("layout: right-hand drive", vaa_layout(1280, 480, 0, 1170, 0, &g) && g.x == 413);
    check("layout: the track and the handle's travel, the track's round end well inside the pill's",
          vaa_layout(1280, 480, 110, 1280, 0, &g) && g.track_w == 264 && vaa_travel(&g) == 240 &&
              g.icon_x + VAA_ICON < g.track_x &&   /* the track's round end inside the pill's round end: */
              abs(g.w - VAA_H / 2 - (g.track_x + g.track_w - VAA_TRACK_H / 2)) + VAA_TRACK_H / 2 <= VAA_H / 2 - 8);
    check("layout: narrower where the room is", vaa_layout(1280, 480, 0, 330, 0, &g) && g.x == 0 && g.w == 330 &&
                                                    g.track_w == 330 - VAA_TRACK_X - VAA_TRACK_RIGHT);
    check("layout: at its minimum", vaa_layout(400, 480, 50, 350, 0, &g) && g.w == VAA_MIN_W && g.x == 50);
    check("layout: too narrow, nothing", !vaa_layout(1280, 480, 0, VAA_MIN_W - 1, 0, &g) && g.w == 0 && g.x == 0);
    check("layout: too low, nothing", !vaa_layout(1280, VAA_TOP + VAA_H - 1, 0, 1280, 0, &g) && g.w == 0);
    vaa_layout(1280, 480, 110, 1280, 0, &g);
    const int travel = vaa_travel(&g);
    check("handle: 0 at 0, the end at the maximum, clamped",
          vaa_handle(&g, 0, 40) == 0 && vaa_handle(&g, 40, 40) == travel && vaa_handle(&g, 99, 40) == travel &&
              vaa_handle(&g, -3, 40) == 0 && vaa_handle(&g, 5, 0) == 0 && travel == g.track_w - VAA_END - VAA_GAP - VAA_HANDLE_W);
    check("handle: rounded", vaa_handle(&g, 1, 40) == (int)(travel / 40.0 + 0.5) &&
                                 vaa_handle(&g, 20, 40) == (int)(travel / 2.0 + 0.5));
    check("fill: none at 0, a gap before the handle", vaa_fill(&g, 0, 40) == 0 && vaa_fill_at(VAA_GAP) == 0 &&
                                                          vaa_fill(&g, 40, 40) == travel - VAA_GAP);
    static uint8_t a[AA_BYTES], b[AA_BYTES];
    const int n = vaa_out_w(&g) * vaa_out_h(&g);
    vaa_base(&g, 0, 1, a);
    check("base: transparent corners, an opaque panel in the middle", a[0] == 0 && a[n - 1] == 0 &&
                                                                          a[vaa_at(&g, g.w / 2, g.h / 2)] == (VAA_SOLID | VAA_PANEL));
    int alphas[16] = {0}, other = 0;
    for (int row = 0; row < g.h; ++row)   /* the pill's own pixels: the shadow is where it has none */
        for (int col = 0; col < g.w; ++col)
            ++alphas[vaa_pill(&g, col, row) < 3 ? 0 : a[vaa_at(&g, col, row)] >> 4];
    for (int k = 1; k < 15; ++k)
        other += k != 6 && k != 10 ? alphas[k] : 0;
    check("base: the pill's outer edge in the screen's opacities (a third, two thirds) only",
          !other && alphas[6] > 0 && alphas[10] > 0 && alphas[0] > 0);
    memcpy(b, a, (size_t)n);
    vaa_bar_at(&g, travel, a);
    vaa_bar_at(&g, travel + 50, b);
    check("track: a handle past its end drawn at the end", !memcmp(a, b, (size_t)n));
    const int dot_x = g.track_x + g.track_w - VAA_END / 2, dot_y = g.track_y + g.track_h / 2;
    check("track at the maximum: the empty end and its dot still there",
          (a[vaa_at(&g, dot_x, dot_y)] & 15) == VAA_ACTIVE && (a[vaa_at(&g, dot_x + 5, dot_y)] & 15) == VAA_TRACK);
    vaa_base(&g, 0, 1, b);
    vaa_bar_at(&g, 0, b);
    check("track at 0: nothing filled before the handle", (b[vaa_at(&g, g.track_x + 1, dot_y)] & 15) == VAA_WHITE ||
                                                              (b[vaa_at(&g, g.track_x + 1, dot_y)] & 15) == VAA_PANEL);
    check("track at 0: the empty part from the handle on", (b[vaa_at(&g, g.track_x + 40, dot_y)] & 15) == VAA_TRACK);
    /* the narrowest: all of it still inside its own width */
    vaa_layout(400, 480, 50, 350, 0, &g);
    vaa_base(&g, 1, 2, a);
    vaa_bar_at(&g, vaa_travel(&g), a);
    check("at its minimum width: the handle stops before the track's end",
          vaa_travel(&g) > 0 && g.track_x + vaa_travel(&g) + VAA_HANDLE_W < g.track_x + g.track_w);
    check("at its minimum width: corners transparent", a[0] == 0 && a[vaa_out_w(&g) - 1] == 0 &&
                                                        a[vaa_out_w(&g) * vaa_out_h(&g) - 1] == 0);
}

/* the pill as it was drawn before the shadow, g->w x g->h bytes: the reference for its own pixels */
static void aa_base_plain(const struct vaa_geom* g, int muted, int type, uint8_t* out)
{
    for (int row = 0; row < g->h; ++row)
        for (int col = 0; col < g->w; ++col) {
            const int c = vaa_pill(g, col, row);
            uint8_t p = (uint8_t)(c < 3 ? 0 : c < 8 ? VAA_THIRD | VAA_PANEL : c < 14 ? VAA_TWO_THIRDS | VAA_PANEL
                                                                                  : VAA_SOLID | VAA_PANEL);
            const int ix = col - g->icon_x, iy = row - g->icon_y;
            if (ix >= 0 && ix < VAA_ICON && iy >= 0 && iy < VAA_ICON) {
                const int ic = vaa_icon(g, ix, iy, muted, type);
                if (ic)
                    p = vaa_edge(g, VAA_WHITE, VAA_PANEL, ic);
            }
            out[row * g->w + col] = p;
        }
}

/* the drawn rectangle's byte at the pill's pixel col, row; 0 past the rectangle */
static int aa_px(const struct vaa_geom* g, const uint8_t* px, int col, int row)
{
    if (col < -VAA_PAD_LEFT || col >= g->w + VAA_PAD_RIGHT || row < -VAA_PAD_TOP || row >= g->h + VAA_PAD_BOTTOM)
        return 0;
    return px[vaa_at(g, col, row)];
}

/* the shadow's byte as it should be at the pill's pixel col, row, looked up in the pill's coverage around it; 0 where the
 * pill itself is drawn */
static int aa_shadow_want(const struct vaa_geom* g, int col, int row)
{
    const int even = (col + row) % 2 == 0, quarter = (col + 4 + (row % 2 ? 2 : 0)) % 4 == 0,
              quarter_down = (row + 4 + (col % 2 ? 2 : 0)) % 4 == 0;
    int below = 0, above = 0, d2 = 99;
    if (vaa_pill(g, col, row) >= 3)
        return 0;
    for (int k = 1; k <= 4; ++k) {
        if (!below && vaa_pill(g, col, row - k) >= 3)
            below = k;
        above |= vaa_pill(g, col, row + k) >= 3;
    }
    for (int i = 0; i < 25; ++i) {
        const int dx = i % 5 - 2, dy = i / 5 - 2, d = dx * dx + dy * dy;
        if (d < d2 && vaa_pill(g, col + dx, row + dy) >= 3)
            d2 = d;
    }
    if (!g->light)
        return (below == 1 && even) || (below == 2 && quarter) || (!below && !above && d2 <= 1 && quarter_down)
                   ? 6 << 4 | VOL_DARK : 0;
    if (below)
        return below == 1 && even ? 6 << 4 | VOL_LIGHT : below <= 2 || even ? 6 << 4 | VOL_EDGE : 0;
    if (above)
        return d2 <= 1 && even ? 6 << 4 | VOL_EDGE : 0;
    return d2 <= 1 || (d2 <= 5 && even) ? 6 << 4 | VOL_EDGE : 0;
}

/* how many pixels of shadow there should be beside the pill, in the columns past its right or left end */
static int aa_side_want(const struct vaa_geom* g, int right)
{
    int c = 0;
    for (int row = -8; row < g->h + 8; ++row)
        for (int d = 0; d < 8; ++d)
            c += aa_shadow_want(g, right ? g->w + d : -1 - d, row) != 0;
    return c;
}

/* how many of the n pixels from col, row on (across, or down) have the byte p */
static int aa_count(const struct vaa_geom* g, const uint8_t* px, int col, int row, int down, int n, int p)
{
    int c = 0;
    for (int i = 0; i < n; ++i)
        c += aa_px(g, px, col + (down ? 0 : i), row + (down ? i : 0)) == p;
    return c;
}

/* the shadow by itself: around the pill only, more below, in an opacity the screen has */
static void test_aa_shadow(void)
{
    static const int widths[4] = {VAA_W, 330, VAA_MIN_W, 341};   /* 341: the patterns' phase the same at both ends */
    static uint8_t px[AA_BYTES + 16], plain[VAA_W * VAA_H];
    int laid = 1, own = 1, inside = 1, alpha = 1, rule = 1, whole = 1, mirror = 1, below = 1, beside = 1, above = 1;
    for (int k = 0; k < 4 * 2 * 2 * 2; ++k) {
        const int fw = widths[k % 4], light = k / 4 % 2, muted = k / 8 % 2, type = 1 + k / 16;
        struct vaa_geom g;
        laid &= vaa_layout(1280, 480, 200, 200 + fw, 0, &g) && g.w == fw && !g.cut_left && !g.cut_right;
        g.light = light;
        memset(px, 0xee, sizeof(px));
        vaa_base(&g, muted, type, px);
        aa_base_plain(&g, muted, type, plain);
        for (int i = vaa_out_w(&g) * vaa_out_h(&g); i < (int)sizeof(px); ++i)
            inside &= px[i] == 0xee;
        for (int row = -8; row < g.h + 8; ++row)
            for (int col = -8; col < g.w + 8; ++col) {
                const int p = aa_px(&g, px, col, row), want = aa_shadow_want(&g, col, row);
                if (vaa_pill(&g, col, row) >= 3) {
                    own &= p == plain[row * g.w + col];
                    continue;
                }
                rule &= p == want;
                alpha &= !p || p >> 4 == 6;
                whole &= !want || (col >= -VAA_PAD_LEFT && col < g.w + VAA_PAD_RIGHT && row >= -VAA_PAD_TOP &&
                                   row < g.h + VAA_PAD_BOTTOM);
                mirror &= fw != 341 || p == aa_px(&g, px, g.w - 1 - col, row);
            }
        /* by hand, 16 pixels under and over the flat middle and 8 down the ends' middle: how many have which byte */
        const int mid = g.w / 2, side = g.h / 2 - 4, grey = 6 << 4 | VOL_LIGHT, soft = 6 << 4 | VOL_EDGE, dark = 6 << 4 | VOL_DARK;
        if (light) {
            below &= aa_count(&g, px, mid, g.h, 0, 16, grey) == 8 && aa_count(&g, px, mid, g.h, 0, 16, soft) == 8 &&
                     aa_count(&g, px, mid, g.h + 1, 0, 16, soft) == 16 && aa_count(&g, px, mid, g.h + 2, 0, 16, soft) == 8 &&
                     aa_count(&g, px, mid, g.h + 3, 0, 16, soft) == 8;
            above &= aa_count(&g, px, mid, -1, 0, 16, soft) == 8 && aa_count(&g, px, mid, -1, 0, 16, 0) == 8;
        } else {
            below &= aa_count(&g, px, mid, g.h, 0, 16, dark) == 8 && aa_count(&g, px, mid, g.h + 1, 0, 16, dark) == 4 &&
                     aa_count(&g, px, mid, g.h + 2, 0, 16, 0) == 16 && aa_count(&g, px, mid, g.h + 3, 0, 16, 0) == 16;
            above &= aa_count(&g, px, -8, -1, 0, g.w + 16, 0) == g.w + 16;
        }
        below &= aa_count(&g, px, mid, g.h + 4, 0, 16, 0) == 16;
        above &= aa_count(&g, px, mid, -2, 0, 16, 0) == 16;
        for (int end = 0; end < 2; ++end) {
            const int at = end ? g.w : -1, out = end ? 1 : -1;
            if (light)
                beside &= aa_count(&g, px, at, side, 1, 8, soft) == 8 && aa_count(&g, px, at + out, side, 1, 8, soft) == 4;
            else
                beside &= aa_count(&g, px, at, side, 1, 8, dark) == 2 && aa_count(&g, px, at + out, side, 1, 8, 0) == 8;
            beside &= aa_count(&g, px, at + 2 * out, side, 1, 8, 0) == 8;
        }
    }
    check("shadow: the widths laid out, nothing cut", laid);
    check("shadow: the pill's own pixels as without it", own);
    check("shadow: nothing written past the rectangle", inside);
    check("shadow: a third opaque everywhere, no alpha the screen does not have", alpha);
    check("shadow: every pixel around the pill by its distance, also at the round ends", rule);
    check("shadow: none cut off at the rectangle's border", whole);
    check("shadow: the left end's mirrors the right end's", mirror);
    check("shadow: four rows below the pill, thinner with the distance (night: two), the fifth empty", below);
    check("shadow: beside the pill one full column, one thinned (night: one in four of one column), then none", beside);
    check("shadow: above the pill one thinned row (night: none), then none", above);
    check("shadow: the rectangle stays in the picture at rest", (int)VAA_PAD_TOP <= (int)VAA_TOP);
}

/* the pill's place does not move for the shadow: at every step of its life where CarPlay's is, which has none; and the
 * shadow leaves nothing behind: at every step the frame has pixels only in the drawn rectangle, after the last one none */
static void test_aa_shadow_slide(void)
{
    enum { STEPS = (VOL_IN_MS + VOL_SHOW_MS + VOL_OUT_MS) / 10 + 4 };
    static int y[2][STEPS], a[2][STEPS];
    int same = 1, slid = 0, x_ok = 1, left = 0;
    for (int look = 0; look < 2; ++look) {
        aa_scene(1280, 0);
        g_carplay = look;
        put_file(VOL_FILE, "1 14 40 0 1\n");
        for (int k = 0; k < STEPS; ++k) {
            vol_policy(1000 + 10 * k);
            y[look][k] = g_sub.vol_in ? g_vol.drawn_y + (look ? 0 : VAA_PAD_TOP) : -1000;
            a[look][k] = g_sub.vol_in ? g_vol.last_alpha : 0;
            if (!look && g_sub.vol_in)
                x_ok &= g_vol.drawn_x == 512 - VAA_PAD_LEFT;
            for (int i = 0; !look && i < g_sub.fw * g_sub.fh; ++i) {
                const int fx = i % g_sub.fw - g_vol.drawn_x, fy = i / g_sub.fw - g_vol.drawn_y;
                left += g_sub.frame[i] && (!g_sub.vol_in || fx < 0 || fx >= g_vol.drawn_w || fy < 0 || fy >= g_vol.drawn_h ||
                                           !g_vol_px[fy * g_vol.drawn_w + fx]);
            }
        }
    }
    for (int k = 0; k < STEPS; ++k) {
        same &= y[0][k] == y[1][k] && a[0][k] == a[1][k];
        slid += y[0][k] != VAA_TOP && y[0][k] != -1000;
    }
    check("shadow: the pill's place and fade at every step as CarPlay's", same && slid > 20 && x_ok);
    check("shadow: no pixel left behind while the bar slides nor after it", !left && !g_sub.vol_in);
    g_carplay = 1;
}

/* only the columns lo..hi have pixels, and the pill's are all there */
static int aa_only_in(int lo, int hi)
{
    for (int row = 0; row < g_sub.fh; ++row)
        for (int col = 0; col < g_sub.fw; ++col)
            if (g_sub.frame[(size_t)row * g_sub.fw + col] && (col < lo || col >= hi))
                return 0;
    struct vaa_geom g;
    vaa_place(&g);
    return g_sub.vol_in && g.x >= lo && g.x + g.w <= hi && aa_frame_diff(&g, vaa_handle(&g, 25, 40), 0, 1) == 0;
}

/* CarPlay's look has no shadow: the pill's rectangle, every pixel as before it */
static void test_carplay_no_shadow(void)
{
    static uint8_t px[VAA_W * VAA_H + 16], plain[VAA_W * VAA_H];
    int same = 1, inside = 1;
    for (int k = 0; k < 2 * 2; ++k) {
        struct vaa_geom g;
        vaa_layout(1280, 480, CP_NAVBAR_W, 1280, 1, &g);
        g.waves = 2;
        vaa_cut(&g, g.x, g.x + g.w);
        memset(px, 0xee, sizeof(px));
        vaa_base(&g, k & 1, 1 + (k >> 1), px);
        aa_base_plain(&g, k & 1, 1 + (k >> 1), plain);
        same &= vaa_out_w(&g) == VAA_W && vaa_out_h(&g) == VAA_H && !g.cut_left && !g.cut_right &&
                !memcmp(px, plain, sizeof(plain));
        for (int i = VAA_W * VAA_H; i < (int)sizeof(px); ++i)
            inside &= px[i] == 0xee;
    }
    check("CarPlay's look: no shadow, the pill's rectangle", same && inside);
}

/* the shadow stays out of the navigation bar's columns; the base follows a cut that changes with the width the same */
static void test_aa_shadow_beside_the_bar(void)
{
    static const int room[5] = {VAA_W, VAA_W + 2, VAA_W + 2 * VAA_SHIFT + 20, VAA_MIN_W, VAA_W};
    int in = 1, cut = 1;
    for (int light = 0; light < 2; ++light)
        for (int right = 0; right < 2; ++right)
            for (int k = 0; k < 5; ++k) {
                const int fw = AA_NAVBAR_W + room[k], lo = right ? 0 : AA_NAVBAR_W, hi = right ? room[k] : fw;
                aa_scene(fw, right);
                put_file(NBT_DAY_NIGHT_SCHEME, light ? "day\n" : 0);
                put_file(VOL_FILE, "1 25 40 0 1\n");
                run_to(1000, 1000 + VOL_IN_MS);
                in &= aa_only_in(lo, hi) && g_vol_day == light;
                /* toward the bar: whole only where the look has room to shift; the pill at its place */
                struct vaa_geom g;
                vaa_place(&g);
                int c = 0;
                for (int row = -VAA_PAD_TOP; row < g.h + VAA_PAD_BOTTOM; ++row)
                    for (int d = 0; d < (right ? VAA_PAD_RIGHT : VAA_PAD_LEFT); ++d)
                        c += aa_px(&g, g_vol_px, right ? g.w + d : -1 - d, row) != 0;
                cut &= k == 2 ? c == aa_side_want(&g, right) : c == 0;
            }
    put_file(NBT_DAY_NIGHT_SCHEME, 0);
    check("shadow: never in the navigation bar's columns nor out of the picture", in);
    check("shadow: cut only where there is no room beside the bar, drawn anew when that changes", cut);

    /* too little room for the pill: nothing at all */
    aa_scene(AA_NAVBAR_W + VAA_MIN_W - 1, 0);
    put_file(VOL_FILE, "1 25 40 0 1\n");
    run_to(1000, 1000 + VOL_IN_MS);
    check("shadow: none without the pill", g_vol.drawn_w == 0 && g_vol.drawn_h == 0 && frame_matches_layers(0, 0, 0));
    g_carplay = 1;
}
int main(void)
{
    snprintf(g_root, sizeof(g_root), "/tmp/test_volume_XXXXXX");
    if (!mkdtemp(g_root)) {
        printf("no temporary folder\n");
        return 1;
    }
    test_pill_restores_trip_box();
    test_pill_restores_fps_in_split_screen();
    test_both_layers_and_mid_animation_clear();
    test_notice_stays_on_top_across_vol_clear();
    test_palettes();
    test_places();
    test_aa_drawn_where_expected();
    test_aa_restores_box_and_fps();
    test_aa_reversal();
    test_aa_mute_and_call();
    test_aa_light();
    test_aa_light_shape();
    test_aa_kind_flip_while_up();
    test_aa_moves_with_the_bar();
    test_aa_pure();
    test_aa_shadow();
    test_aa_shadow_slide();
    test_aa_shadow_beside_the_bar();
    test_carplay();
    test_carplay_no_shadow();
    printf("%d checks, %d failed\n", g_n, g_bad);
    root_remove();
    return g_bad != 0;
}
