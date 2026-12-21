#pragma once
#include "cluster_text.hpp"
#include "wa6_font.hpp"

namespace music {
// All dimensions in the 6WA's drawing coordinates. The font's cap height
// is 100 units. Round final positions only, so spacing stays proportional.
const int kTracking = 5;
inline const short* glyph(char c, bool bold) {
    unsigned i=(c>=32 && c<=126 ? c : ' ')-32;
    return bold ? type6wa::bold+type6wa::boldIndex[i] : type6wa::regular+type6wa::regularIndex[i];
}
inline double width(const std::string& s,int h,bool bold) {
    double w=0;
    for(size_t i=0;i<s.size();++i) w+=(glyph(s[i],bold)[0]+kTracking)*h*.01;
    return s.empty() ? 0 : w-kTracking*h*.01;
}
inline std::string clean(const std::string& utf8) {
    const std::vector<unsigned> codes=ctext::codePoints(utf8);
    std::string s;
    for(size_t i=0;i<codes.size();++i){
        unsigned c=codes[i];
        if(c==10 || c==13)break;
        if(c>=192 && c<=255)c="AAAAAAACEEEEIIIIDNOOOOO OUUUUYPSaaaaaaaceeeeiiiidnooooo ouuuuypy"[c-192];
        if(c>=0x300 && c<=0x36f)continue;
        if(c==0x2018 || c==0x2019)c=39;
        if(c==0x2013 || c==0x2014)c='-';
        if(c<32 || c>126)c=' ';
        if(c==' ' && (s.empty() || s[s.size()-1]==' '))continue;
        s+=(char)c;
    }
    while(!s.empty() && s[s.size()-1]==' ')s.erase(s.size()-1);
    return s;
}
inline std::string artistLine(std::string value){
    // Some players append audio-quality badges to the artist field.
    const char* labels[]={"Lossless","Hi-Res Lossless","Dolby Atmos"};
    for(unsigned i=0;i<sizeof(labels)/sizeof(*labels);++i){
        size_t n=strlen(labels[i]);
        if(value.size()>n+1 && value[value.size()-n-1]==' ' &&
           !strcasecmp(value.c_str()+value.size()-n,labels[i])){
            value.erase(value.size()-n-1);
            while(!value.empty() && strchr(" -|/",value[value.size()-1]))value.erase(value.size()-1);
            break;
        }
    }
    return value;
}
inline std::string fit(const std::string& s,int h,bool bold,int room,int maxChars){
    double w=0;
    for(size_t i=0;i<s.size();++i){
        w+=(glyph(s[i],bold)[0]+kTracking)*h*.01;
        if(w>room || (int)i>=maxChars){
            std::string part=s.substr(0,i);
            while(!part.empty() && (part[part.size()-1]==' ' || part[part.size()-1]=='.' ||
                  (int)part.size()+3>maxChars || width(part+"...",h,bold)>room))part.erase(part.size()-1);
            return part.empty() ? "" : part+"...";
        }
    }
    return s;
}
inline void letters(const std::string& s,double x,int baseline,int h,bool bold,bool centre=false){
    if(centre)x-=width(s,h,bold)*.5;
    for(size_t i=0;i<s.size();++i){
        const short* p=glyph(s[i],bold);
        double advance=(*p++ + kTracking)*h*.01;
        while(*p){
            int n=*p++;
            std::vector<Pt> points;
            for(int j=0;j<n;++j,p+=2){
                Pt pt=P(x+p[0]*h*.01,baseline+p[1]*h*.01);
                if(points.empty() || points.back().x!=pt.x || points.back().y!=pt.y)points.push_back(pt);
            }
            if(points.size()>=3)polyline(points,3);
        }
        x+=advance;
    }
}
struct Track {
    std::string title,artist,eta;
    bool paused;
    Track():paused(false){}
    bool operator!=(const Track& b)const{return eta!=b.eta || title!=b.title || artist!=b.artist || paused!=b.paused;}
};
inline Track read(const char* state,const char* audio,const char* aa,const char* cp) {
    Track result;
    char buf[1024]; FILE* f=fopen(state,"r"); if(!f)return result;
    size_t n=fread(buf,1,sizeof(buf)-1,f); fclose(f); buf[n]=0;
    if(!strstr(buf,"state=running"))return result;
    bool carplay=strstr(buf,"kind=carplay")!=0;
    int mode=0;
    f=fopen(audio,"r");
    if(f){ if(fscanf(f,"%d",&mode)!=1)mode=0; fclose(f); }
    if(mode!=2 && mode!=3)return result;
    f=fopen(carplay?cp:aa,"r"); if(!f)return result;
    if(fgets(buf,sizeof(buf),f)){
        result.title=clean(buf);
        if(!result.title.empty()){
            if(strchr(buf,'\n') && fgets(buf,sizeof(buf),f))result.artist=artistLine(clean(buf));
            if(result.artist==result.title)result.artist.clear();
            result.paused=mode==3;
        }
    }
    fclose(f); return result;
}
inline void draw(const Track& t, uint8_t etaInk, uint8_t musicInk){
    const bool hasTime = !t.eta.empty();
    colour(g_inst, hasTime ? etaInk : musicInk);
    if (hasTime) {
        const int cx = t.title.empty() ? 98 : 154;
        letters("ETA", cx, 108, 8, true, true);
        letters(t.eta, cx, 122, 12, false, true);
    }
    if (t.title.empty()) return;
    if (hasTime && etaInk != musicInk) colour(g_inst, musicInk);
    int x = 8;
    if (t.paused) {
        for (int a=10; a<=14; a+=4) polyline(carrow::band(carrow::mk(a,99),carrow::mk(a,107),.85));
        x = 20;
    }
    const int room = (hasTime ? 121 : 188)-x;
    const int h = 12;
    letters(fit(t.title,h,false,room,22),x,t.artist.empty()?114:108,h,false);
    letters(fit(t.artist,9,true,room,27),x,120,9,true);
}
}
