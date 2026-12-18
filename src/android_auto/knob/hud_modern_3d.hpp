// hud_modern_3d.hpp - Modern 3D perspective HUD renderer + live HUD top-line formatter
// Ported from PR #73 (Rainer Tok, BMW F11/F15 6WA full-colour windscreen HUD).
// Included by nbt_cluster.cpp after Pt, P(), polyline(), colour(), lineWidth(), clearInst(),
// g_inst, g_item, g_xf, and struct Lane are declared.
#ifndef NBT_HUD_MODERN_3D_HPP
#define NBT_HUD_MODERN_3D_HPP

#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace hud3d {

const char* const kModern3dFlag   = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/hud-modern-3d";
const char* const kHudTopModeFile = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/hud-top-mode";
const char* const kColorScheme    = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/color-scheme";
const char* const kHeadlights     = "/fs/ram3/nbt-aa-headlights";
const double kPi = 3.14159265358979323846;

struct Theme {
    uint8_t arrowMain;
    uint8_t arrowBevel;
    uint8_t crossRoad;
    uint8_t laneActive;
    uint8_t laneInactive;
    uint8_t laneDivider;
    uint8_t speedRing;
    uint8_t speedDisc;
    uint8_t speedInk;
    uint8_t alertRing;
    uint8_t alertFill;
    uint8_t alertInk;
};

inline Theme modernDay() {
    Theme t;
    t.arrowMain    = 0x04; // pure bright white 3D top face
    t.arrowBevel   = 0x0D; // cool slate-grey 3D extruded underside/wall
    t.crossRoad    = 0x0D; // converging 3D perspective road lines
    t.laneActive   = 0x02; // vivid BMW amber-orange
    t.laneInactive = 0x0D; // soft cool grey
    t.laneDivider  = 0x0D; // dashed grey lane dividers
    t.speedRing    = 0x05; // traffic-sign red
    t.speedDisc    = 0x04; // white disc
    t.speedInk     = 0x09; // opaque jet-black digits
    t.alertRing    = 0x05; // traffic-sign red triangle
    t.alertFill    = 0x04; // white interior
    t.alertInk     = 0x09; // jet-black camera icon
    return t;
}

inline Theme amberNight() {
    Theme t = modernDay();
    t.arrowMain    = 0x02; // BMW amber-orange top 3D face
    t.arrowBevel   = 0x0D; // subtle slate-grey 3D wall
    t.laneActive   = 0x04; // bright white active lane against amber
    return t;
}

inline Theme selectTheme() {
    FILE* f = fopen(kColorScheme, "r");
    if (f) {
        char buf[24] = {0};
        if (fgets(buf, sizeof(buf), f)) {
            fclose(f);
            if (!strncmp(buf, "day", 3)) return modernDay();
            if (!strncmp(buf, "night", 5)) return amberNight();
        } else {
            fclose(f);
        }
    }
    f = fopen(kHeadlights, "r");
    if (f) {
        char buf[64] = {0};
        if (fgets(buf, sizeof(buf), f)) {
            const char* p = strstr(buf, "headlights");
            if (p) {
                while (*p && *p != ':') ++p;
                if (*p == ':' && atoi(p + 1) > 0) { fclose(f); return amberNight(); }
            }
        }
        fclose(f);
    }
    return modernDay();
}

// HUD top-line mode from hud-top-mode: 0=street, 1=eta-dist, 2=eta-time, 3=off
inline int readTopMode() {
    FILE* f = fopen(kHudTopModeFile, "r");
    if (!f) return 0;
    char buf[32] = {0};
    if (!fgets(buf, sizeof(buf), f)) buf[0] = 0;
    fclose(f);
    if (!strncmp(buf, "eta-dist", 8)) return 1;
    if (!strncmp(buf, "eta-time", 8) || !strncmp(buf, "eta", 3)) return 2;
    if (!strncmp(buf, "off", 3)) return 3;
    return 0;
}

inline std::string formatEtaMin(long long sec) {
    if (sec < 0) return "";
    if (sec < 60) return "<1 min";
    const long long mins = (sec + 30) / 60;
    char b[24];
    if (mins >= 60) snprintf(b, sizeof(b), "%lldh %lldm", mins / 60, mins % 60);
    else snprintf(b, sizeof(b), "%lld min", mins);
    return b;
}

inline std::string formatTopLine(int mode, const std::string& etaText, long long etaSec,
                                 const std::string& destDist, const std::string& destUnit) {
    if (mode == 3) return "";
    const std::string minStr = formatEtaMin(etaSec);
    if (mode == 2) { // ETA + time (arrival clock + remaining duration)
        if (!etaText.empty() && !minStr.empty()) return etaText + "  " + minStr;
        if (!etaText.empty()) return etaText;
        return minStr;
    }
    if (mode == 1) { // ETA + distance
        std::string dd = destDist;
        for (size_t i = 0; i < dd.size(); ++i) if (dd[i] == ',') dd[i] = '.';
        const std::string distStr = (!dd.empty() && !destUnit.empty()) ? (dd + " " + destUnit) : dd;
        if (!etaText.empty() && !distStr.empty()) return etaText + "  " + distStr;
        if (!minStr.empty() && !distStr.empty()) return minStr + "  " + distStr;
        if (!distStr.empty()) return distStr;
        return !etaText.empty() ? etaText : minStr;
    }
    return "";
}

struct V { double x, y; };
inline V mkV(double x, double y) { V v; v.x = x; v.y = y; return v; }
inline V normV(V a) { double l = hypot(a.x, a.y); return l > 1e-6 ? mkV(a.x / l, a.y / l) : mkV(0.0, -1.0); }

struct RawCoordsGuard {
    bool prev;
    RawCoordsGuard() : prev(g_xf) { g_xf = false; }
    ~RawCoordsGuard() { g_xf = prev; }
};

inline void drawDisc(double cx, double cy, double r) {
    std::vector<Pt> q;
    for (int i = 0; i < 18; ++i) {
        const double a = i * (2.0 * kPi / 18.0);
        q.push_back(P(cx + sin(a) * r, cy - cos(a) * r));
    }
    polyline(q, 3);
}

inline void drawRect(double x0, double y0, double x1, double y1) {
    std::vector<Pt> q;
    q.push_back(P(x0, y0)); q.push_back(P(x1, y0));
    q.push_back(P(x1, y1)); q.push_back(P(x0, y1));
    polyline(q, 3);
}

inline void strokeSeg(double x0, double y0, double x1, double y1, double halfW) {
    V d = normV(mkV(x1 - x0, y1 - y0));
    V l = mkV(-d.y * halfW, d.x * halfW);
    std::vector<Pt> q;
    q.push_back(P(x0 + l.x, y0 + l.y)); q.push_back(P(x1 + l.x, y1 + l.y));
    q.push_back(P(x1 - l.x, y1 - l.y)); q.push_back(P(x0 - l.x, y0 - l.y));
    polyline(q, 3);
}

inline void drawFilledGlyph(char c, double x0, double y0, double sc, double halfW) {
    static const int segs[10][7] = {
        {1,1,1,0,1,1,1}, // 0
        {0,0,1,0,0,1,0}, // 1
        {1,0,1,1,1,0,1}, // 2
        {1,0,1,1,0,1,1}, // 3
        {0,1,1,1,0,1,0}, // 4
        {1,1,0,1,0,1,1}, // 5
        {1,1,0,1,1,1,1}, // 6
        {1,0,1,0,0,1,0}, // 7
        {1,1,1,1,1,1,1}, // 8
        {1,1,1,1,0,1,1}  // 9
    };
    if (c < '0' || c > '9') return;
    const int* s = segs[c - '0'];
    const double w = 4.0 * sc, h = 8.0 * sc, m = 4.0 * sc;
    if (s[0]) strokeSeg(x0,     y0,     x0 + w, y0,     halfW);
    if (s[1]) strokeSeg(x0,     y0,     x0,     y0 + m, halfW);
    if (s[2]) strokeSeg(x0 + w, y0,     x0 + w, y0 + m, halfW);
    if (s[3]) strokeSeg(x0,     y0 + m, x0 + w, y0 + m, halfW);
    if (s[4]) strokeSeg(x0,     y0 + m, x0,     y0 + h, halfW);
    if (s[5]) strokeSeg(x0 + w, y0 + m, x0 + w, y0 + h, halfW);
    if (s[6]) strokeSeg(x0,     y0 + h, x0 + w, y0 + h, halfW);
}

inline void drawSpeedSign(double cx, double cy, double r, int limit, const Theme& th) {
    if (limit <= 0) return;
    RawCoordsGuard raw;
    colour(g_inst, th.speedRing);
    drawDisc(cx, cy, r);
    colour(g_inst, th.speedDisc);
    drawDisc(cx, cy, r * 0.83);

    char num[8]; snprintf(num, sizeof(num), "%d", limit);
    const size_t len = strlen(num);
    const double h = (len >= 3) ? r * 0.74 : r * 0.94;
    const double sc = h / 8.0, dw = 4.0 * sc, gap = sc * (len >= 3 ? 1.25 : 1.65);
    const double hw = std::max(0.55, h * 0.056);
    const double total = len * dw + (len > 1 ? (len - 1) * gap : 0.0);

    colour(g_inst, th.speedInk);
    double x0 = cx - total * 0.5;
    for (size_t k = 0; k < len; ++k, x0 += dw + gap) {
        const double xShift = (num[k] == '1') ? -0.4 * sc : 0.0;
        drawFilledGlyph(num[k], x0 + xShift, cy - h * 0.5, sc, hw);
    }
}

inline void drawCameraAlert(double cx, double cy, double r, const Theme& th) {
    RawCoordsGuard raw;
    colour(g_inst, th.alertRing);
    {
        std::vector<Pt> tri;
        tri.push_back(P(cx, cy - r * 0.96));
        tri.push_back(P(cx + r * 0.98, cy + r * 0.80));
        tri.push_back(P(cx - r * 0.98, cy + r * 0.80));
        polyline(tri, 3);
    }
    colour(g_inst, th.alertFill);
    {
        std::vector<Pt> inner;
        inner.push_back(P(cx, cy - r * 0.46));
        inner.push_back(P(cx + r * 0.62, cy + r * 0.58));
        inner.push_back(P(cx - r * 0.62, cy + r * 0.58));
        polyline(inner, 3);
    }
    colour(g_inst, th.alertInk);
    drawRect(cx - r * 0.25, cy + r * 0.06, cx + r * 0.20, cy + r * 0.37);
    drawRect(cx + r * 0.20, cy + r * 0.12, cx + r * 0.31, cy + r * 0.25);
    drawRect(cx - r * 0.05, cy + r * 0.37, cx + r * 0.05, cy + r * 0.54);
    colour(g_inst, th.alertFill);
    drawRect(cx - r * 0.09, cy + r * 0.15, cx + r * 0.06, cy + r * 0.28);
}

inline void drawLanes3d(const std::vector<Lane>& lanes, double xLeft, double xRight,
                        double yBase, double yTop, const Theme& th) {
    if (lanes.empty()) return;
    RawCoordsGuard raw;
    static const double ang[10] = { 0, 0, -45, 45, -90, 90, -135, 135, 0, 0 };
    const size_t cnt = lanes.size() < 5 ? lanes.size() : 5;
    const double hFull = yBase - yTop;
    const bool giant = (hFull > 50.0);
    const double span = xRight - xLeft;
    const double maxStep = giant ? 24.0 : 16.5;
    const double step = cnt <= 1 ? 0.0 : std::min(maxStep, span / (double)(cnt - 1));
    const double cx = (xLeft + xRight) * 0.5;
    const double x0 = cx - step * (cnt - 1) * 0.5;
    const double sc = std::min(1.75, std::max(1.0, hFull / 42.0));

    if (cnt >= 2) {
        colour(g_inst, th.laneDivider);
        const double dw = giant ? 1.0 : 0.65;
        for (size_t i = 0; i + 1 < cnt; ++i) {
            const double dx = x0 + (i + 0.5) * step;
            if (giant) {
                drawRect(dx - dw, yBase - hFull * 0.88, dx + dw, yBase - hFull * 0.68);
                drawRect(dx - dw, yBase - hFull * 0.54, dx + dw, yBase - hFull * 0.34);
                drawRect(dx - dw, yBase - hFull * 0.20, dx + dw, yBase - hFull * 0.02);
            } else {
                drawRect(dx - dw, yBase - hFull * 0.80, dx + dw, yBase - hFull * 0.50);
                drawRect(dx - dw, yBase - hFull * 0.34, dx + dw, yBase - hFull * 0.06);
            }
        }
    }

    for (size_t i = 0; i < cnt; ++i) {
        const double lx = x0 + i * step;
        const bool take = lanes[i].take;
        const int sh = (lanes[i].shape >= 1 && lanes[i].shape <= 9) ? lanes[i].shape : 1;
        colour(g_inst, take ? th.laneActive : th.laneInactive);

        const double hw = (take ? 2.4 : 1.7) * sc;
        const double hl = (take ? 8.0 : 6.2) * sc;
        const double hhw = (take ? 5.6 : 4.2) * sc;
        const double knee = yBase - hFull * 0.45;
        const double arm = std::min(hFull * 0.36, (step > 0 ? step * 0.44 : 16.0));

        if (sh == 1 || sh == 8 || sh == 9) {
            const double tipY = yTop + (take ? 0.0 : hFull * 0.10);
            drawRect(lx - hw, tipY + hl * 0.85, lx + hw, yBase);
            std::vector<Pt> head;
            head.push_back(P(lx, tipY));
            head.push_back(P(lx + hhw, tipY + hl));
            head.push_back(P(lx - hhw, tipY + hl));
            polyline(head, 3);
        } else {
            const double rad = ang[sh] * kPi / 180.0;
            const double dx = sin(rad), dy = -cos(rad);
            const double tx = lx + dx * arm, ty = knee + dy * arm;
            strokeSeg(lx, yBase, lx, knee, hw);
            strokeSeg(lx, knee, tx, ty, hw);
            const double px = -dy, py = dx;
            std::vector<Pt> head;
            head.push_back(P(tx + dx * hl * 0.65, ty + dy * hl * 0.65));
            head.push_back(P(tx - dx * hl * 0.25 + px * hhw, ty - dy * hl * 0.25 + py * hhw));
            head.push_back(P(tx - dx * hl * 0.25 - px * hhw, ty - dy * hl * 0.25 - py * hhw));
            polyline(head, 3);
        }
    }
}

// 3D perspective road-plane projection (tilted ~60-deg road plane + 4 px extruded 3D slab)
inline V proj3d(double u, double v, double cx, double yTop, double yBot) {
    const double dCam = 0.72;
    const double p = dCam / (dCam + v);
    const double p1 = dCam / (dCam + 1.0);
    const double yn = (1.0 - p) / (1.0 - p1);
    return mkV(cx + u * p, yBot - yn * (yBot - yTop));
}

inline void drawWorldQuad3d(double u0a, double u0b, double v0, double u1a, double u1b, double v1,
                            double cx, double yTop, double yBot) {
    V a = proj3d(u0a, v0, cx, yTop, yBot), b = proj3d(u0b, v0, cx, yTop, yBot);
    V c = proj3d(u1b, v1, cx, yTop, yBot), d = proj3d(u1a, v1, cx, yTop, yBot);
    std::vector<Pt> q;
    q.push_back(P(a.x, a.y)); q.push_back(P(b.x, b.y));
    q.push_back(P(c.x, c.y)); q.push_back(P(d.x, d.y));
    polyline(q, 3);
}

inline std::vector<V> buildArrowPoly3d(const std::vector<V>& wpath, double halfW, double headLenU, double headHalfU,
                                       double cx, double yTop, double yBot) {
    const double vToU = 82.0;
    std::vector<V> clean;
    for (size_t i = 0; i < wpath.size(); ++i) {
        if (clean.empty() || fabs(wpath[i].x - clean.back().x) > 0.02 || fabs((wpath[i].y - clean.back().y) * vToU) > 0.05)
            clean.push_back(wpath[i]);
    }
    const size_t n = clean.size();
    std::vector<V> out;
    if (n < 2) return out;

    std::vector<V> sideL, sideR;
    for (size_t i = 0; i < n; ++i) {
        V d1 = i > 0 ? normV(mkV(clean[i].x - clean[i - 1].x, (clean[i].y - clean[i - 1].y) * vToU))
                     : normV(mkV(clean[1].x - clean[0].x, (clean[1].y - clean[0].y) * vToU));
        V d2 = i + 1 < n ? normV(mkV(clean[i + 1].x - clean[i].x, (clean[i + 1].y - clean[i].y) * vToU)) : d1;
        V l1 = mkV(-d1.y, d1.x), l2 = mkV(-d2.y, d2.x);
        V ml = normV(mkV(l1.x + l2.x, l1.y + l2.y));
        double c = ml.x * l1.x + ml.y * l1.y;
        if (c < 0.45) c = 0.45;
        const double k = halfW / c;
        sideL.push_back(mkV(clean[i].x + ml.x * k, clean[i].y + (ml.y * k) / vToU));
        sideR.push_back(mkV(clean[i].x - ml.x * k, clean[i].y - (ml.y * k) / vToU));
    }
    V dEnd = normV(mkV(clean[n - 1].x - clean[n - 2].x, (clean[n - 1].y - clean[n - 2].y) * vToU));
    V lEnd = mkV(-dEnd.y, dEnd.x);
    V tipW  = mkV(clean[n - 1].x + dEnd.x * headLenU,  clean[n - 1].y + (dEnd.y * headLenU) / vToU);
    V wingL = mkV(clean[n - 1].x + lEnd.x * headHalfU, clean[n - 1].y + (lEnd.y * headHalfU) / vToU);
    V wingR = mkV(clean[n - 1].x - lEnd.x * headHalfU, clean[n - 1].y - (lEnd.y * headHalfU) / vToU);

    std::vector<V> wpoly;
    for (size_t i = 0; i < sideL.size(); ++i) wpoly.push_back(sideL[i]);
    wpoly.push_back(wingL);
    wpoly.push_back(tipW);
    wpoly.push_back(wingR);
    for (size_t i = sideR.size(); i-- > 0;) wpoly.push_back(sideR[i]);

    for (size_t i = 0; i < wpoly.size(); ++i)
        out.push_back(proj3d(wpoly[i].x, wpoly[i].y, cx, yTop, yBot));
    return out;
}

inline void drawExtrudedPoly3d(const std::vector<V>& top, double dxWall, double dzWall, uint8_t bevelCol, uint8_t topCol) {
    if (top.size() < 3) return;
    colour(g_inst, bevelCol);
    std::vector<Pt> botPts;
    for (size_t i = 0; i < top.size(); ++i)
        botPts.push_back(P(top[i].x + dxWall, top[i].y + dzWall));
    polyline(botPts, 3);

    for (size_t i = 0; i < top.size(); ++i) {
        const V& a = top[i];
        const V& b = top[(i + 1) % top.size()];
        const double ex = b.x - a.x, ey = b.y - a.y;
        if (ey * dxWall - ex * dzWall > 1.5) {
            std::vector<Pt> wall;
            wall.push_back(P(a.x, a.y));
            wall.push_back(P(b.x, b.y));
            wall.push_back(P(b.x + dxWall, b.y + dzWall));
            wall.push_back(P(a.x + dxWall, a.y + dzWall));
            polyline(wall, 3);
        }
    }

    colour(g_inst, topCol);
    std::vector<Pt> topPts;
    for (size_t i = 0; i < top.size(); ++i)
        topPts.push_back(P(top[i].x, top[i].y));
    polyline(topPts, 3);
}

inline void drawPerspectiveRoad3d(double cx, double yTop, double yBot, bool showCross, double vCross, uint8_t roadCol) {
    colour(g_inst, roadCol);
    drawWorldQuad3d(-19.5, -16.2, 0.02, -19.5, -16.2, 0.96, cx, yTop, yBot);
    drawWorldQuad3d( 16.2,  19.5, 0.02,  16.2,  19.5, 0.96, cx, yTop, yBot);
    if (showCross) {
        drawWorldQuad3d(-50.0, -19.5, vCross - 0.055, -50.0, -19.5, vCross + 0.055, cx, yTop, yBot);
        drawWorldQuad3d( 19.5,  50.0, vCross - 0.055,  19.5,  50.0, vCross + 0.055, cx, yTop, yBot);
    }
}

inline void drawManeuver3d(int type, bool hasAngle, long long angle, const std::string& exits,
                           double cx, double yTop, double yBot, const Theme& th) {
    RawCoordsGuard raw;
    const double dxW = 1.1, dzW = 4.0;

    // 1. 3D Perspective Roundabout: dimmed full ring + bright 3D extruded active entry -> arc -> exit arrow!
    if ((type >= 32 && type <= 35) || (type >= 43 && type <= 46)) {
        const bool cw = (type == 32 || type == 33 || type == 43 || type == 44); // left-hand traffic (clockwise)
        // exitDeg: 0 = straight ahead (top), +90 = right, -90 = left, 180 = U-turn back
        double exitDeg = hasAngle ? (cw ? (double)angle - 180.0 : 180.0 - (double)angle) : (cw ? -90.0 : 90.0);
        const double vc = 0.50, rInW = 14.0, rOutW = 22.0;
        const double rMidU = 0.5 * (rInW + rOutW);
        const double rInV = 0.17, rOutV = 0.27;
        const double rMidV = 0.5 * (rInV + rOutV);

        // Dimmed 3D perspective side-exit road stubs on the ground plane
        if (!exits.empty()) {
            colour(g_inst, th.crossRoad);
            for (size_t i = 0; i < exits.size();) {
                const double d = (180.0 - atof(exits.c_str() + i)) * kPi / 180.0;
                const double su = sin(d), cv = cos(d);
                V p0 = proj3d(su * (rOutW - 1.0), vc + cv * rOutV, cx, yTop, yBot);
                V p1 = proj3d(su * (rOutW + 13.0), vc + cv * (rOutV + 0.15), cx, yTop, yBot);
                strokeSeg(p0.x, p0.y, p1.x, p1.y, 2.2);
                const size_t e = exits.find(',', i);
                if (e == std::string::npos) break;
                i = e + 1;
            }
        }

        // Full roundabout ring in dimmed road colour (so the whole traffic circle is visible, BMW HUD style)
        colour(g_inst, th.crossRoad);
        for (int half = 0; half < 2; ++half) {
            std::vector<Pt> poly;
            for (int i = 0; i <= 12; ++i) {
                const double a = (half * 12 + i) * (kPi / 12.0);
                V p = proj3d(sin(a) * rOutW, vc + cos(a) * rOutV, cx, yTop, yBot);
                poly.push_back(P(p.x, p.y));
            }
            for (int i = 12; i >= 0; --i) {
                const double a = (half * 12 + i) * (kPi / 12.0);
                V p = proj3d(sin(a) * rInW, vc + cos(a) * rInV, cx, yTop, yBot);
                poly.push_back(P(p.x, p.y));
            }
            polyline(poly, 3);
        }

        // Bright 3D extruded active path: entry stem -> driven arc around the ring -> exit arrow!
        // Angle convention: 0 = top (+v), +90 = right (+u), 180 = bottom (-v), -90 = left (-u).
        // Right-hand traffic (CCW on screen): entry at +180 deg, sweeping DOWN in angle (+180 -> +90 -> 0 -> -90 -> -150).
        // Left-hand traffic  (CW on screen):  entry at -180 deg, sweeping UP in angle   (-180 -> -90 -> 0 -> +90 -> +150).
        double startDeg = cw ? -180.0 : 180.0;
        double endDeg = exitDeg;
        if (!cw) {
            while (endDeg > 165.0) endDeg -= 360.0;
            while (endDeg < -195.0) endDeg += 360.0;
        } else {
            while (endDeg < -165.0) endDeg += 360.0;
            while (endDeg > 195.0) endDeg -= 360.0;
        }
        const double sweep = endDeg - startDeg;
        const int steps = std::max(4, (int)(fabs(sweep) / 22.0) + 1);

        std::vector<V> pathW;
        pathW.push_back(mkV(0.0, 0.0));
        for (int i = 0; i <= steps; ++i) {
            const double deg = startDeg + sweep * ((double)i / (double)steps);
            const double r = deg * kPi / 180.0;
            pathW.push_back(mkV(sin(r) * rMidU, vc + cos(r) * rMidV));
        }
        const double er = endDeg * kPi / 180.0;
        pathW.push_back(mkV(sin(er) * (rOutW + 13.5), vc + cos(er) * (rOutV + 0.16)));

        std::vector<V> activePoly = buildArrowPoly3d(pathW, 5.0, 14.5, 13.5, cx, yTop, yBot);
        drawExtrudedPoly3d(activePoly, dxW, dzW, th.arrowBevel, th.arrowMain);
        return;
    }

    // 2. Destination flag
    if (type >= 39 && type <= 42) {
        drawPerspectiveRoad3d(cx, yTop, yBot, false, 0.5, th.crossRoad);
        for (int pass = 0; pass < 2; ++pass) {
            const double ox = pass == 0 ? dxW : 0.0, oy = pass == 0 ? dzW : 0.0;
            colour(g_inst, pass == 0 ? th.arrowBevel : th.arrowMain);
            drawRect(cx - 10.0 + ox, yTop + 6.0 + oy, cx - 5.5 + ox, yBot - 4.0 + oy);
            std::vector<Pt> flag;
            flag.push_back(P(cx - 5.5 + ox, yTop + 6.0 + oy));
            flag.push_back(P(cx + 23.0 + ox, yTop + 16.5 + oy));
            flag.push_back(P(cx - 5.5 + ox, yTop + 27.0 + oy));
            polyline(flag, 3);
        }
        return;
    }

    // 3. 3D Perspective U-turn
    if (type == 11 || type == 12) {
        const double s = (type == 11) ? -1.0 : 1.0;
        drawPerspectiveRoad3d(cx, yTop, yBot, false, 0.5, th.crossRoad);
        std::vector<V> wpath;
        const double rU = 17.5, vArch = 0.58;
        wpath.push_back(mkV(-s * rU, 0.0));
        wpath.push_back(mkV(-s * rU, vArch));
        for (int k = 1; k <= 5; ++k) {
            const double a = k * (kPi / 5.0);
            wpath.push_back(mkV(-s * cos(a) * rU, vArch + sin(a) * 0.24));
        }
        wpath.push_back(mkV(s * rU, 0.22));
        std::vector<V> topPoly = buildArrowPoly3d(wpath, 7.0, 18.0, 17.0, cx, yTop, yBot);
        drawExtrudedPoly3d(topPoly, dxW, dzW, th.arrowBevel, th.arrowMain);
        return;
    }

    // 4. 3D Perspective Turn & Straight Arrows
    double angDeg = 0.0;
    switch (type) {
        case 5: case 15: case 23: case 25: case 27: angDeg = -45.0; break;
        case 6: case 16: case 24: case 26: case 28: angDeg =  45.0; break;
        case 7: case 13: case 17: case 19:          angDeg = -90.0; break;
        case 8: case 14: case 18: case 20:          angDeg =  90.0; break;
        case 9:                                     angDeg = -125.0; break;
        case 10:                                    angDeg =  125.0; break;
        default:                                    angDeg = 0.0; break;
    }

    const bool isTurn = fabs(angDeg) > 1.0;
    const double vTurn = 0.50;
    drawPerspectiveRoad3d(cx, yTop, yBot, isTurn && fabs(angDeg) >= 75.0, vTurn, th.crossRoad);

    std::vector<V> wpath;
    if (!isTurn) {
        wpath.push_back(mkV(0.0, 0.0));
        wpath.push_back(mkV(0.0, 0.62));
        std::vector<V> topPoly = buildArrowPoly3d(wpath, 9.2, 24.0, 22.0, cx, yTop, yBot);
        drawExtrudedPoly3d(topPoly, dxW, dzW, th.arrowBevel, th.arrowMain);
    } else {
        const double s = (angDeg < 0.0) ? -1.0 : 1.0;
        const double absA = fabs(angDeg);
        const double aRad = absA * kPi / 180.0;
        const double rU = (absA >= 75.0) ? 15.0 : 11.0;
        const double rV = (absA >= 75.0) ? 0.20 : 0.16;
        const double vStartCurve = vTurn - rV;

        wpath.push_back(mkV(0.0, 0.0));
        wpath.push_back(mkV(0.0, vStartCurve));
        for (int step = 1; step <= 4; ++step) {
            const double t = (aRad * step) / 4.0;
            const double u = s * rU * (1.0 - cos(t));
            const double v = vStartCurve + sin(t) * rV;
            wpath.push_back(mkV(u, v));
        }
        V last = wpath.back();
        const double du = sin(angDeg * kPi / 180.0);
        const double dv = cos(angDeg * kPi / 180.0);
        const double armU = (absA >= 75.0) ? 19.0 : 16.0;
        wpath.push_back(mkV(last.x + du * armU, last.y + dv * 0.22));

        const double headSpan = (absA >= 75.0) ? 21.0 : 19.0;
        std::vector<V> topPoly = buildArrowPoly3d(wpath, 8.4, 22.0, headSpan, cx, yTop, yBot);
        drawExtrudedPoly3d(topPoly, dxW, dzW, th.arrowBevel, th.arrowMain);
    }
}

inline void renderScene(unsigned target, int big, bool hasAngle, long long angle,
                        const std::string& curExits, const std::vector<Lane>& lanes,
                        int speedLimit, bool alert, bool showBigLanes) {
    const Theme th = selectTheme();
    clearInst(target);
    g_inst = target;
    g_item = 0;
    lineWidth(target, 2);

    const bool hasSpeed = speedLimit > 0;
    const bool hasBadges = hasSpeed || alert;
    const bool manyLanes = showBigLanes && lanes.size() >= 4;
    const double arrowCx = hasBadges ? 62.0 : 84.0;

    if (showBigLanes && !lanes.empty()) {
        const double lLeft = 28.0;
        const double lRight = hasBadges ? (manyLanes ? 95.0 : 94.0) : 138.0;
        drawLanes3d(lanes, lLeft, lRight, 110.0, 16.0, th);
    } else {
        drawManeuver3d(big, hasAngle, angle, curExits, arrowCx, 8.0, 108.0, th);
    }

    if (hasSpeed && alert) {
        drawSpeedSign(123.0, 28.0, 18.5, speedLimit, th);
        drawCameraAlert(123.0, 82.0, 18.0, th);
    } else if (hasSpeed) {
        drawSpeedSign(121.0, 58.0, 21.5, speedLimit, th);
    } else if (alert) {
        drawCameraAlert(121.0, 59.0, 21.0, th);
    }
}

} // namespace hud3d

#endif
