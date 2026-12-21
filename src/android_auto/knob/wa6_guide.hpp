#pragma once


#include "wa6_palette.hpp"

#include "wa6_music.hpp"
#include "wa6_lanes.hpp"
#include "wa6_idle.hpp"

const int kwa6SpeedX = 155;
const int kwa6MissingSlot = -1000;

void wa6Disc(int x, int y, int r) {
    std::vector<Pt> polygon;
    for (int i=0; i<24; ++i) {
        const double a = 2 * M_PI * i / 24;
        polygon.push_back(P(x + r * cos(a), y + r * sin(a)));
    }
    polyline(polygon, 3);
}

std::string wa6Number(int number) {
    char text[16];
    snprintf(text, sizeof(text), "%d", number);
    return text;
}

void guidePlate(int x, int y, int width, int height) {
    std::vector<Pt> box;
    box.push_back(P(x - width / 2, y - height / 2));
    box.push_back(P(x + width / 2, y - height / 2));
    box.push_back(P(x + width / 2, y + height / 2));
    box.push_back(P(x - width / 2, y + height / 2));
    polyline(box, 3);
}

void wa6Plaque(int limit, int x, int y) {
    if (guideUsPlaque()) {
        colour(g_inst, kwa6Palette.main);
        guidePlate(x, y, 39, 38);
        colour(g_inst, kwa6Palette.cutout);
        guidePlate(x, y, 35, 34);
        colour(g_inst, kwa6Palette.main);
        music::letters("SPEED", x, y - 8, 5, true, true);
        music::letters("LIMIT", x, y - 2, 5, true, true);
        music::letters(wa6Number(limit), x, y + 15, 13, true, true);
        return;
    }
    colour(g_inst, kwa6Palette.limitRing);
    wa6Disc(x, y, 21);
    colour(g_inst, kwa6Palette.cutout);
    wa6Disc(x, y, 17);
    colour(g_inst, kwa6Palette.limitDigits);
    const int h = limit >= 100 ? 14 : 18;
    music::letters(wa6Number(limit), x, y + h/2, h, true, true);
}

void wa6SpeedColumn(int limit, int speed, bool red, bool metric) {
    if (limit) wa6Plaque(limit, kwa6SpeedX, 29);
    if (speed < 0) return;
    colour(g_inst, red ? kwa6Palette.speedOver : kwa6Palette.speed);
    music::letters(wa6Number(speed), kwa6SpeedX, 77, 26, true, true);
    colour(g_inst, kwa6Palette.units);
    music::letters(metric ? "km/h" : "mph", kwa6SpeedX, 91, 9, true, true);
}

void wa6Idle(int limit, int speed, int heading, int reading, bool oil, bool red, bool metric) {
    const int headingX = 28, headingY = 64, slotX = 85;
    if (heading >= 0) {
        static const char* const points[] = {"N","NE","E","SE","S","SW","W","NW"};
        colour(g_inst, kwa6Palette.compassRing);
        wa6Disc(headingX, headingY, 19);
        colour(g_inst, kwa6Palette.cutout);
        wa6Disc(headingX, headingY, 17);
        colour(g_inst, kwa6Palette.main);
        music::letters(points[heading], headingX, headingY+7, 14, false, true);
    }
    if (reading != kwa6MissingSlot) {
        colour(g_inst, kwa6Palette.main);
        music::letters(wa6Number(reading), slotX, 77, 16, false, true);
        if (oil) {
            wa6Disc(slotX-5, 85, 2);
            colour(g_inst, kwa6Palette.cutout);
            wa6Disc(slotX-5, 85, 1);
            colour(g_inst, kwa6Palette.units);
            music::letters(metric ? "C" : "F", slotX+3, 91, 9, true, true);
        } else {
            if (kwa6Palette.units != kwa6Palette.main) colour(g_inst, kwa6Palette.units);
            music::letters(metric ? "km" : "mi", slotX, 91, 9, true, true);
        }
    }
    wa6SpeedColumn(limit, speed, red, metric);
}

// Fit the BMW vectors uniformly, including the bounds of circles and thick strokes.
bool wa6Frame(gv::Items& shapes,int width,int height) {
    int x0=32767,y0=32767,x1=-32767,y1=-32767;
    for(size_t i=0;i<shapes.size();++i){
        const gv::Item& it=shapes[i];
        int r=it.kind==gv::kFill?0:(it.size+1)/2;
        for(size_t j=0;j<it.p.size();++j){
            x0=std::min(x0,it.p[j].x-r); y0=std::min(y0,it.p[j].y-r);
            x1=std::max(x1,it.p[j].x+r); y1=std::max(y1,it.p[j].y+r);
        }
    }
    if(x0>=x1 || y0>=y1)return false;
    const double scale=std::min(double(width-8)/(x1-x0),double(height-8)/(y1-y0));
    for(size_t i=0;i<shapes.size();++i){
        gv::Item& it=shapes[i];
        for(size_t j=0;j<it.p.size();++j){
            it.p[j].x=int(.5+width*.5+(it.p[j].x-(x0+x1)*.5)*scale);
            it.p[j].y=int(.5+height*.5+(it.p[j].y-(y0+y1)*.5)*scale);
        }
        if(it.kind!=gv::kFill)it.size=std::max(1,int(it.size*scale+.5));
    }
    unsigned inst=g_inst;
    for (size_t i=0; i<shapes.size(); ++i) {
        // BMW uses dark polygons to cut out parts of some icons.
        const bool cutout = gv::fillIndex(shapes[i].rgba) == 0x0a;
        shapes[i].colour = cutout ? kwa6Palette.cutout : kwa6Palette.arrow;
    }
    gvDraw(inst, shapes, (size_t)-1, true, true);
    g_inst=inst;
    return true;
}
// Keep BMW's background and dividers aligned with the phone arrows, including
// its eight-lane window on wide roads. Preserve the lane pitch when fitting x.
bool wa6BmwLanes(const gv::Display& display, const wa6lanes::LaneRow& row) {
    std::vector<bool> take;
    for (size_t i=0; i<row.size(); ++i) {
        bool recommended = false;
        for (size_t j=0; j<row[i].size(); ++j) recommended |= row[i][j].take;
        take.push_back(recommended);
    }
    gv::LanePlacement layout;
    gv::Items shapes = gv::lanes(display, take, -1, &layout);
    if (shapes.empty() || (shapes.size()==1 && display.lane[7])) return false;

    int x0=32767, y0=32767, x1=-32767, y1=-32767;
    for (size_t i=0; i<shapes.size(); ++i) {
        const gv::Item& item = shapes[i];
        const int pad = item.kind == gv::kFill ? 0 : (item.size+1)/2;
        for (size_t j=0; j<item.p.size(); ++j) {
            x0=std::min(x0,item.p[j].x-pad); x1=std::max(x1,item.p[j].x+pad);
            y0=std::min(y0,item.p[j].y-pad); y1=std::max(y1,item.p[j].y+pad);
        }
    }
    if (x0>=x1 || y0>=y1) return false;
    const double sx = std::min(180.0/(x1-x0), 36.0/layout.pitch);
    const double sy = 26.0/(y1-y0);
    const double left = 98 - (x0+x1)*0.5*sx;
    for (size_t i=0; i<shapes.size(); ++i) {
        gv::Item& item = shapes[i];
        const bool background = i==0 && display.lane[7];
        item.colour = background ? kwa6Palette.laneBackground : kwa6Palette.laneOther;
        for (size_t j=0; j<item.p.size(); ++j) {
            item.p[j] = P(left + item.p[j].x*sx, 97 + (item.p[j].y-y0)*sy);
        }
        if (item.kind != gv::kFill) item.size = std::max(1, (int)floor(item.size*std::min(sx,sy)+.5));
    }
    const unsigned inst = g_inst;
    gvDraw(inst, shapes, (size_t)-1, true, true);
    g_inst = inst;
    const wa6lanes::LaneRow visible(row.begin()+layout.first, row.begin()+layout.first+layout.count);
    wa6lanes::laneArrows(visible, left+layout.firstCentre*sx, 98, layout.pitch*sx,
                       kwa6Palette.laneOther, kwa6Palette.laneTake);
    return true;
}

void wa6Guide(int type, bool hasAngle, long long angle, const std::string& exits,
              int limit, int speed, const music::Track& track, bool red,
              const wa6lanes::LaneRow& lanes, gv::Items shapes,
              const gv::Display& bmw, bool metric) {
    const bool compact = !lanes.empty() || !track.title.empty() || !track.eta.empty();
    const int width = 116, height = compact ? 91 : 116;
    if (!wa6Frame(shapes, width, height)) {
        carrow::Style st = carrow::style6wa();
        st.fillOnly=true; st.x0=8; st.x1=width-8; st.y0=7; st.y1=height-7;
        st.u=compact ? .69 : 1.05;
        colour(g_inst, kwa6Palette.arrow);
        lineWidth(g_inst, 0);
        const std::vector<carrow::Poly> parts=carrow::maneuver(type, hasAngle, angle, exits, st);
        for (size_t i=0; i<parts.size(); ++i) polyline(parts[i].p, parts[i].type);
    }
    lineWidth(g_inst, 0);
    if (lanes.empty()) {
        music::draw(track, kwa6Palette.eta, kwa6Palette.music);
    } else if (!wa6BmwLanes(bmw, lanes)) {
        const double step = std::min(36.0, 180.0/lanes.size());
        wa6lanes::laneArrows(lanes, 98-(lanes.size()-1)*.5*step, 98, step,
                           kwa6Palette.laneOther, kwa6Palette.laneTake);
    }
    wa6SpeedColumn(limit, speed, red, metric);
}
