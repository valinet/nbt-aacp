#pragma once

// gpsLine supplies a clockwise heading in millionths of a degree.
struct wa6Compass {
    int sector;
    long long changed;
    wa6Compass():sector(-1),changed(-2000){}
    int update(long long now, int speed, int bearing) {
        // A valid position at rest may lack a bearing. Hold only a previous moving fix.
        if(speed>=0 && speed<3000) return sector;
        if(speed<0 || bearing<0 || bearing>360000000) return sector=-1;
        double degrees=bearing/1e6;
        double delta=fabs(degrees-sector*45);
        if(sector>=0 && (delta<=27.5 || delta>=332.5)) return sector;
        if(now-changed<2000) return sector;
        changed=now;
        return sector=int((degrees+22.5)/45)%8;
    }
    int read(long long now) {
        const char* path="/fs/ram3/nbt-aa-gps";
        struct stat st;
        if(stat(path,&st)!=0 || st.st_mtime>time(0) || time(0)-st.st_mtime>30) return sector=-1;
        FILE* f=fopen(path,"r");
        if(!f) return sector=-1;
        int lat,lon,speed,bearing,valid,alt,hasAlt;
        int count=fscanf(f,"%d%d%d%d%d%d%d",&lat,&lon,&speed,&bearing,&valid,&alt,&hasAlt);
        fclose(f);
        if(count!=7 || (valid!=0 && valid!=1) || (!lat && !lon) || lat< -900000000 || lat>900000000 ||
           lon< -1800000000 || lon>1800000000) return sector=-1;
        return update(now,speed,valid ? bearing : -1);
    }
};
