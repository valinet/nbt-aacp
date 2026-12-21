#pragma once

// Commas separate physical lanes, plus joins directions on the same stem ("4h+1o,1o", nav.state branches=).
// Own namespace: upstream nbt_cluster.cpp has its own Lane, LaneRow and parseLanes (one direction per lane).
namespace wa6lanes {
struct LaneDirection { int shape; bool take; };
typedef std::vector<LaneDirection> Lane;
typedef std::vector<Lane> LaneRow;
LaneRow parseLanes(const std::string& s) {
    LaneRow row;
    if (s.empty()) return row;
    row.push_back(Lane());
    for (size_t i=0;;i+=3) {
        if (i+1>=s.size() || s[i]<'0' || s[i]>'9' || (s[i+1]!='h' && s[i+1]!='o') ||
            row.size()>10 || row.back().size()>=6) return LaneRow();
        LaneDirection d={s[i]-'0',s[i+1]=='h'};
        row.back().push_back(d);
        if (i+2==s.size()) return row;
        if (s[i+2]==',') row.push_back(Lane());
        else if (s[i+2]!='+') return LaneRow();
    }
}

void laneArrows(const LaneRow& row, double firstCentre, double top, double step,
                uint8_t grey, uint8_t white) {
    static const double angle[]={0,0,-45,45,-90,90,-135,135,0,0};
    if (row.empty()) return;
    const double scale=step<34 ? step/34 : 1;
    // Paint the filled branches last so the shared stem remains bright.
    for (int pass=0;pass<2;++pass) {
        colour(g_inst, pass ? white : grey);
        for (size_t i=0;i<row.size();++i) {
            double cx=firstCentre+i*step;
            for (size_t j=0;j<row[i].size();++j) {
                LaneDirection d=row[i][j];
                if (d.take!=pass || !d.shape) continue;
                std::vector<carrow::V> p;
                p.push_back(carrow::mk(0,22));
                if (d.shape>=8) {
                    double x=d.shape==8 ? -10 : 10;
                    p.push_back(carrow::mk(0,6)); p.push_back(carrow::mk(x,6)); p.push_back(carrow::mk(x,13));
                } else if (d.shape==1) p.push_back(carrow::mk(0,6));
                else {
                    carrow::V k=carrow::mk(0,12);
                    p.push_back(k); p.push_back(carrow::at(k,angle[d.shape],7));
                }
                carrow::Shape a=carrow::arrow(p, d.take ? 2.4 : 1.7, 5.0, 5.0, 3);
                for (size_t k=0;k<a.p.size();++k) {
                    a.p[k].x=cx+a.p[k].x*scale;
                    a.p[k].y=top+a.p[k].y;
                }
                polyline(a);
            }
        }
    }
}
} // namespace wa6lanes
