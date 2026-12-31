/* Host test of nbt_decoder.c's oil temperature box (oil_setting / oil_cold / oil_policy).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined \
 *       -Isrc/android_auto/decoder/test_volume_stub -Isrc/android_auto/decoder/ffmpeg -Isrc/android_auto/decoder \
 *       src/android_auto/decoder/test_oil_host.c -lm -lpthread -ldl -o test_oil && ./test_oil [picture.ppm]
 */
#define main decoder_main
#include "nbt_decoder.c"
#undef main

static int g_bad, g_n;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_bad;
        printf("FAIL %s\n", what);
    }
}

static uint8_t g_test_frame[1280 * 480];

static void reset(const char* setting)
{
    memset(&g_sub, 0, sizeof(g_sub));
    memset(&g_vol, 0, sizeof(g_vol));
    memset(&g_lay, 0, sizeof(g_lay));
    memset(&g_win, 0, sizeof(g_win));
    memset(&g_oil, 0, sizeof(g_oil));
    memset(g_test_frame, 0, sizeof(g_test_frame));
    g_mini = 0;
    g_sub.fw = 1280;
    g_sub.fh = 480;
    g_sub.frame = g_test_frame;
    g_win.shown = 1;
    g_lay.bar = AA_NAVBAR_W;
    g_oil.on = 1;
    g_oil.warm = -1;
    oil_setting(setting, &g_oil.target, &g_oil.fahrenheit);
}

/* a second with this oil temperature, in the lines the plugin writes */
static int second(double oil, long long now)
{
    char cds[300];
    snprintf(cds, sizeof(cds), "sensors.fuel {\"fuel\":{\"range\":833,\"reserve\":0,\"tanklevel\":52}}\n"
             "engine.temperature {\"temperature\":{\"engine\":80,\"oil\":%g}}\ndriving.speedActual {\"speedActual\":50}\n", oil);
    oil_policy(cds, now);
    return g_sub.oil_in;
}

/* a second with both temperatures; oil below -90: the car does not send it */
static int both(double coolant, double oil, long long now)
{
    char cds[200], o[40] = "";
    if (oil > -90)
        snprintf(o, sizeof(o), ",\"oil\":%g", oil);
    snprintf(cds, sizeof(cds), "engine.temperature {\"temperature\":{\"engine\":%g%s}}\n", coolant, o);
    oil_policy(cds, now);
    return g_sub.oil_in;
}

static int drawn(void)   /* pixels in the frame */
{
    int n = 0;
    for (size_t i = 0; i < sizeof(g_test_frame); ++i)
        n += g_test_frame[i] != 0;
    return n;
}

static int box_whole(void)   /* the frame is the box and nothing else */
{
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 1280; ++x) {
            const int c = x - oil_x(), r = y - OIL_Y;
            const uint8_t want = c >= 0 && c < OIL_W && r >= 0 && r < OIL_H ? g_oil_px[r * OIL_W + c] : 0;
            if (g_test_frame[y * 1280 + x] != want)
                return 0;
        }
    return 1;
}

static void test_setting(void)
{
    static const struct { const char* text; int target, f; } t[] = {
        {"", 80, 0}, {"80", 80, 0}, {"80C\n", 80, 0}, {"90 C", 90, 0}, {"176F\n", 80, 1}, {"194 f", 90, 1},
        {"5", 40, 0}, {"999F", 130, 1}, {"-20", 40, 0}, {"warm", 80, 0}};
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); ++i) {
        int target = -1, f = -1;
        oil_setting(t[i].text, &target, &f);
        check(t[i].text, target == t[i].target && f == t[i].f);
    }
}

static void test_warm_up(void)
{
    reset("176F");
    check("cold start shown", second(5, 1000));
    check("in F", g_oil.value == 41);
    check("only the box is in the picture", box_whole() && drawn() > OIL_W * OIL_H * 9 / 10);
    g_sub.upload = 0;
    second(5, 2000);
    check("nothing uploaded without a change", !g_sub.upload);
    second(6, 3000);
    check("a new value is uploaded", g_sub.upload && g_oil.value == 43);
    const int fill = g_oil.fill;
    check("the bar grows", second(60, 4000) && g_oil.fill > fill && g_oil.fill < OIL_W - 2 * OIL_BAR_X);
    check("at the target: still there", second(80, 5000) && g_oil.fill == OIL_W - 2 * OIL_BAR_X);
    check("back under it: the time starts again", second(79, 8000) && second(80, 9000) && second(80, 13000));
    check("5 s at the target: gone", !second(80, 14000));
    check("nothing left of it", drawn() == 0);
    check("a little cooler: stays away", !second(66, 20000));
    check("15 degrees cooler: back", second(64, 21000));
}

static void test_not_shown(void)
{
    reset("80C");
    check("warm from the start: never shown", !second(95, 1000) && drawn() == 0);
    reset("80C");
    oil_policy("", 1000);
    check("no car data", !g_sub.oil_in);
    oil_policy("engine.temperature {\"temperature\":{\"engine\":80}}\n", 2000);
    check("a car without the oil's", !g_sub.oil_in && g_oil.warm == -1);
    check("a value that means unknown", !second(255, 3000) && !second(-60, 4000) && g_oil.warm == -1);
    check("then a real one, below zero", second(-12, 5000) && g_oil.value == -12 && g_oil.fill == 0);
    oil_policy("", 6000);
    check("the value goes: the box too", !g_sub.oil_in && drawn() == 0);
    second(20, 7000);
    g_win.shown = 0;
    check("our window hidden", !second(20, 8000));
    g_win.shown = 1;
    check("and again", second(20, 9000));
    g_oil.on = 0;
    check("switched off", !second(20, 10000) && drawn() == 0);
}

static void test_hot(void)
{
    reset("176F");   /* the F82 M4 while warming up, 2026-12-31: coolant 58 C, oil 43 C */
    check("the oil's value, not the coolant's", both(58, 43, 500) && g_oil.value == 109);
    uint8_t black[48], red[48], p[48];
    reset("176F");
    sub_palette_make(black);
    check("108 C, the N55's economy: nothing", !both(108, 108, 1000) && !both(108, 108, 20000));
    check("hot oil alone: nothing", !both(100, 135, 30000) && !both(100, 142, 40000));
    check("a short peak: nothing", !both(117, 117, 50000) && !both(116, 116, 53000) && !both(117, 117, 56000));
    check("5 s at the coolant's limit: red", both(118, 118, 61000) && g_oil.red && g_oil.fill == FILL_COOLANT);
    check("in F", g_oil.value == 244);
    check("only the box is in the picture", box_whole() && drawn() > OIL_W * OIL_H * 9 / 10);
    int own = 1, reds = 0;
    for (int i = 0; i < OIL_W * OIL_H; ++i) {
        own &= (g_oil_px[i] & 15) < SUB_BOX_FIRST + SUB_BOX_STEPS;
        reds += g_oil_px[i] >> 4 == 15 && !(g_oil_px[i] & 15);
    }
    check("red with text", own && reds > OIL_W * OIL_H / 2 && reds < OIL_W * OIL_H * 9 / 10);
    sub_palette_make(red);
    check("only entry 0 changed", memcmp(black, red, 3) && !memcmp(black + 3, red + 3, 45));
    g_notice_colour = 2;
    sub_palette_make(p);
    check("red over the notice's green", !memcmp(p, red, 3));
    g_notice_colour = 0;
    g_sub.upload = 0;
    both(118, 118, 62000);
    check("nothing uploaded without a change", !g_sub.upload);
    check("a little cooler: stays", both(113, 113, 63000) && g_oil.red);
    check("5 degrees below: gone", !both(112, 112, 64000) && !g_oil.red && drawn() == 0);
    sub_palette_make(p);
    check("the palette as before", !memcmp(p, black, 48));
    both(100, 143, 70000);
    check("the oil's own limit", both(100, 143, 75000) && g_oil.fill == FILL_OIL && g_oil.value == 289);
    check("then the coolant too", both(120, 151, 76000) && g_oil.fill == FILL_COOLANT && g_oil.value == 248);
    g_win.shown = 0;
    check("our window hidden", !both(120, 151, 77000) && !g_oil.red);
    g_win.shown = 1;
    check("and at once again", both(120, 151, 78000) && g_oil.red);
    g_oil.on = 0;
    check("switched off", !both(120, 151, 79000) && !g_oil.red);
    reset("80C");
    both(120, -99, 1000);
    check("a car without the oil's", both(120, -99, 6000) && g_oil.red && g_oil.value == 120);
    check("the values go: the box too", (oil_policy("", 7000), !g_sub.oil_in) && !g_oil.red);
    check("unknown values", !both(255, 255, 8000) && !both(255, 255, 20000));
    reset("80C");   /* the frame rate box is black from entry 0 */
    fps_draw(30, 0, 0);
    g_fps.value = 30;
    g_sub.fps_in = 1;
    both(120, 120, 1000);
    both(120, 120, 6000);
    int zero = 0;
    for (int i = 0; i < FPS_W * FPS_H; ++i)
        zero += g_fps_px[i] >> 4 && !(g_fps_px[i] & 15);
    check("the frame rate box does not turn red", g_oil.red && !zero);
    const char* wide[2] = {I_COOLANT "390\xb0" "F", I_OIL "390\xb0" "F"};
    check("the widest texts fit", panel_width(wide[0]) <= OIL_W - 12 && panel_width(wide[1]) <= OIL_W - 12);
}

static void test_place(void)
{
    reset("80C");
    second(20, 1000);
    check("above the trip box", OIL_Y + OIL_H <= PANEL_Y && oil_x() + OIL_W == PANEL_X + PANEL_W);
    check("clear of the volume pill", (1280 + VAA_W) / 2 < oil_x());
    g_lay.right = 1;
    check("clear of a bar on the right", oil_x() + OIL_W <= 1280 - AA_NAVBAR_W);
    int own = 1;   /* only the trip box's palette entries: the volume popup changes the others */
    for (int i = 0; i < OIL_W * OIL_H; ++i)
        own &= !g_oil_px[i] || ((g_oil_px[i] & 15) >= SUB_BOX_FIRST && (g_oil_px[i] & 15) < SUB_BOX_FIRST + SUB_BOX_STEPS);
    check("in the trip box's colours", own);
    for (int f = 0; f < 2; ++f) {   /* the widest texts fit */
        reset(f ? "266F" : "130C");
        char text[24];
        snprintf(text, sizeof(text), I_OIL "%d\xb0%s", f ? 266 : -49, f ? "F" : "C");
        check("text fits", panel_width(text) <= OIL_W - 2 * 6);
    }
}

static void test_volume_over_it(void)
{
    reset("80C");
    second(20, 1000);
    g_vol_px[0] = 0;
    memset(g_vol_px, 0xfa, VAA_W * VAA_H);
    vol_put_rect(oil_x() - 100, OIL_Y + 10, VAA_W, VAA_H, g_vol_px, 15);
    check("covered", !box_whole());
    vol_clear();
    check("whole again after the volume popup", box_whole());
}

/* the box at three temperatures and too hot as RGB, on a map-like grey */
static void picture(const char* path)
{
    static const double at[4] = {5, 41, 76, 118};
    static uint8_t rgb[(OIL_H + 24) * 4 * (OIL_W + 24)][3];
    const int W = 4 * (OIL_W + 24), H = OIL_H + 24;
    for (int i = 0; i < W * H; ++i)
        memset(rgb[i], 60, 3);
    for (int k = 0; k < 4; ++k) {
        reset("176F");
        both(at[k], at[k], 1000);
        both(at[k], at[k], 6000);
        for (int i = 0; i < OIL_W * OIL_H; ++i) {
            const int index = g_oil_px[i] & 15, a = (g_oil_px[i] >> 4) * 17;
            uint8_t* d = rgb[(12 + i / OIL_W) * W + k * (OIL_W + 24) + 12 + i % OIL_W];
            for (int c = 0; c < 3 && a; ++c)
                d[c] = (uint8_t)(((index ? (index - SUB_BOX_FIRST) * 255 / (SUB_BOX_STEPS - 1) : g_oil_rgb[c]) * a +
                                  d[c] * (255 - a)) / 255);
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6 %d %d 255\n", W, H);
    fwrite(rgb, 3, (size_t)W * H, f);
    fclose(f);
}

int main(int argc, char** argv)
{
    test_setting();
    test_warm_up();
    test_not_shown();
    test_hot();
    test_place();
    test_volume_over_it();
    if (argc > 1)
        picture(argv[1]);
    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
