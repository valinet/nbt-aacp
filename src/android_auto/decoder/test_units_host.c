/* Host test of nbt_decoder.c's units: the info box's texts ("Units" in Display > Overlay, decoder.units).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -U_FORTIFY_SOURCE \
 *       -Isrc/android_auto/decoder/test_volume_stub -Isrc/android_auto/decoder/ffmpeg -Isrc/android_auto/decoder \
 *       src/android_auto/decoder/test_units_host.c -Wl,--wrap=open -lm -lpthread -ldl -o test_units && ./test_units [picture.pgm]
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

/* the car's files, as nbt_knob and the plugin write them */
static const char *g_kombi_text, *g_cds_text;
int __real_open(const char*, int, ...);
int __wrap_open(const char* path, int flags, ...)
{
    const char* const text = !strcmp(path, TRIP_KOMBI_FILE) ? g_kombi_text : !strcmp(path, TRIP_CDS_FILE) ? g_cds_text : 0;
    if (!strncmp(path, "/fs/", 4)) {
        int p[2];
        if (!text || pipe(p))
            return -1;
        if (write(p[1], text, strlen(text)) < 0)
            return -1;
        close(p[1]);
        return p[0];
    }
    return __real_open(path, flags, 0644);
}

/* as an F82 from the US sends it (2026-12-31): its fuel is 1, litres, beside mpg */
#define US_CAR                                                                                                            \
    "{\"units\":{\"airPressure\":3,\"consumption\":3,\"date\":2,\"time\":1,\"temperature\":2,\"fuel\":1,\"distance\":2,"                 \
    "\"speedometerDigital\":2,\"sportPower\":2,\"sportTorque\":2,\"electricConsumption\":1}}"
#define UK_CAR "{\"units\":{\"consumption\":2,\"distance\":2,\"fuel\":1,\"temperature\":1}}"
#define EU_CAR "{\"units\":{\"airPressure\":1,\"consumption\":1,\"date\":1,\"distance\":1,\"fuel\":1,\"temperature\":1,\"time\":2}}"
#define CDS(cons, cu, speed, su, v)                                                                                       \
    "driving.averageConsumption {\"averageConsumption\":{\"averageConsumption1\":9,\"averageConsumption2\":" cons            \
    ",\"unit\":" cu "}}\ndriving.averageSpeed {\"averageSpeed\":{\"averageSpeed1\":9,\"averageSpeed2\":" speed ",\"unit\":" su \
    "}}\nsensors.fuel {\"fuel\":{\"range\":448,\"reserve\":0,\"tanklevel\":45}}\n"                                            \
    "sensors.temperatureExterior {\"temperatureExterior\":3.0}\nengine.temperature {\"temperature\":{\"engine\":96,\"oil\":99}}\n" \
    "driving.speedActual {\"speedActual\":" v "}\nsensors.battery {\"battery\":85}\n"

static void test_which(void)
{
    static const struct { const char *car, *set; Units want; int temp; } t[] = {
        {"", "", {1, 1, 1, 1}, 0},           {US_CAR, "", {3, 2, 3, 2}, 1},   {EU_CAR, "", {1, 1, 1, 1}, 1},
        {UK_CAR, "", {2, 2, 1, 1}, 1}, {"{\"units\":{\"consumption\":1,\"fuel\":3}}", "", {1, 1, 3, 1}, 0},
        {US_CAR, "metric\n", {1, 1, 1, 1}, 1}, {EU_CAR, "us\n", {3, 2, 3, 2}, 1}, {"", "uk\n", {2, 2, 1, 1}, 1},
        {US_CAR, "furlong\n", {3, 2, 3, 2}, 1}, {"{\"units\":{\"distance\":2,\"fuel\":9,\"temperature\":0}}", "", {1, 2, 1, 1}, 0}};
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); ++i) {
        units_set(t[i].car, t[i].set);
        check(t[i].car, !memcmp(&g_units, &t[i].want, sizeof(Units)) && g_units_temp == t[i].temp);
    }
}

static int is(const char* got, const char* want)
{
    if (!strcmp(got, want))
        return 1;
    printf("  \"%s\", not \"%s\"\n", got, want);
    return 0;
}

static void test_texts(void)
{
    char b[40];
#define CONS(v, from, want) (cons_text(b, sizeof(b), "", v, from), is(b, want))
#define SPEED(v, from, want) (speed_text(b, sizeof(b), v, from), is(b + 1, want))
    units_set(EU_CAR, "");
    check("a metric car: as before", CONS(7.4, U_L100, "7.4 L/100km") && SPEED(42.1, 1, "42.1 km/h") && CONS(112.5, U_L100, "112 L/100km"));
    check("nothing used, metric", CONS(0, U_L100, "0.0 L/100km"));
    units_set(US_CAR, "");
    check("a US car's averages are not turned", CONS(20.3, U_MPG_US, "20.3 mpg") && SPEED(32.1, 2, "32.1 mph"));
    check("litres to mpg", CONS(10, U_L100, "23.5 mpg") && CONS(1, U_L100, "99+ mpg") && CONS(0, U_L100, "99+ mpg"));
    units_set(US_CAR, "metric");
    check("a US car shown in metric", CONS(20.3, U_MPG_US, "11.6 L/100km") && SPEED(32.1, 2, "51.7 km/h"));
    units_set(US_CAR, "uk");
    check("US to UK gallons", CONS(20.3, U_MPG_US, "24.4 mpg"));
    units_set("{\"units\":{\"consumption\":4}}", "");
    check("km/L", CONS(8, U_L100, "12.5 km/L") && CONS(12.5, U_KM_L, "12.5 km/L"));
}

static uint8_t g_pic[PANEL_H_MAX * 6][PANEL_W];
static int g_pic_rows;
/* the box drawn from the two files */
static void box(const char* name, const char* car, const char* set, const char* kombi, const char* cds, int paged, int page)
{
    units_set(car, set);
    g_kombi_text = kombi;
    g_cds_text = cds;
    g_panel.paged = paged;
    g_panel.w = paged ? PANEL_PAGED_W : PANEL_W;
    g_panel.h = PANEL_H;
    g_panel.pages = 2;
    g_panel.page = page;
    g_panel.have = 0;
    panel_compose();
    check(name, g_panel.have);
    for (int y = 0; y < g_panel.h && g_pic_rows < PANEL_H_MAX * 6; ++y)
        memcpy(g_pic[g_pic_rows++], g_panel.draw + y * g_panel.w, g_panel.w);
}

int main(int argc, char** argv)
{
    static const char kombi[] = "start=8:05\nhours=1\nminutes=44\nkm=130\ncons=203\nspeed=321\n";
    test_which();
    test_texts();
    box("US, parked", US_CAR, "", kombi, CDS("20.3", "3", "32.1", "2", "0"), 0, 1);
    box("metric car", EU_CAR, "", "start=12:04\nhours=0\nminutes=44\nkm=30\ncons=74\nspeed=421\n", CDS("7.4", "1", "42.1", "1", "0"), 0, 1);
    box("US car without the cluster's values", US_CAR, "", "", CDS("20.3", "3", "32.1", "2", "0"), 0, 1);
    box("US, Trip", US_CAR, "", kombi, CDS("20.3", "3", "32.1", "2", "0"), 1, 1);
    box("US, Vehicle", US_CAR, "", kombi, CDS("20.3", "3", "32.1", "2", "0"), 1, 2);
    box("UK", EU_CAR, "uk", kombi, CDS("20.3", "3", "32.1", "2", "0"), 0, 1);
    units_set(US_CAR, "");
    const char* const row[3] = {I_RANGE "621 mi", I_CAN "16 gal", I_DROP "99+ mpg"};
    check("the widest line fits", panel_width(row[0]) + 16 + panel_width(row[1]) + 12 + panel_width(row[2]) <= PANEL_W - 2 * PANEL_PAD_X);
    check("the average at the title's end fits", panel_width("Trip computer") + 10 + 10 + panel_width(I_GAUGE "155.0 mph") < PANEL_W - 2 * PANEL_PAD_X);
    const char* const small[2] = {I_RANGE "621 mi", I_CAN "16 gal"};
    check("the small box's line fits", panel_width(small[0]) + 12 + panel_width(small[1]) <= PANEL_PAGED_W - 2 * PANEL_PAD_X);
    if (argc > 1) {
        FILE* f = fopen(argv[1], "wb");
        if (f) {
            fprintf(f, "P5 %d %d 255\n", PANEL_W, g_pic_rows);
            fwrite(g_pic, PANEL_W, (size_t)g_pic_rows, f);
            fclose(f);
        }
    }
    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
