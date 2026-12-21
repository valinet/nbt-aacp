#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <sys/stat.h>

namespace wa6trip {
const double kKmhPerMph = 1.609344;

struct Sample {
    double actual, range, oil;
    Sample() : actual(-1), range(-1), oil(-100) {}
};

// Trip values are JSON from CDS, prefixed with the exact property name.
inline void number(const char* line, const char* prefix, const char* key,
                   double minimum, double maximum, double& out) {
    const size_t prefixSize = strlen(prefix);
    if (strncmp(line, prefix, prefixSize)) return;
    const char* value = strstr(line + prefixSize, key);
    if (!value) return;
    value += strlen(key);
    value += strspn(value, " \t");
    if (*value++ != ':') return;
    char* tail;
    double n = std::strtod(value, &tail);
    if (tail == value || !(n >= minimum && n < maximum)) return;
    tail += strspn(tail, " \t");
    if (*tail == '}' || *tail == ',') out = n;
}

inline Sample parse(FILE* f) {
    Sample sample;
    char line[240];
    while (fgets(line, sizeof(line), f)) {
        number(line, "driving.speedActual ", "\"speedActual\"", 0, 400, sample.actual);
        number(line, "sensors.fuel ", "\"range\"", 0, 2000, sample.range);
        number(line, "engine.temperature ", "\"oil\"", -40, 200, sample.oil);

    }
    return sample;
}

inline Sample read() {
    FILE* f = fopen("/fs/ram3/nbt-aa-trip", "r");
    if (!f) return Sample();
    struct stat st;
    const time_t now = time(0);
    const bool fresh = fstat(fileno(f), &st) == 0 && now >= st.st_mtime && now - st.st_mtime <= 2;
    const Sample sample = fresh ? parse(f) : Sample();
    fclose(f);
    return sample;
}

inline int roundDisplay(double value) { return (int)std::floor(value + 0.5); }

inline bool isOverLimit(double speedKmh, int limit, bool metric) {
    if (speedKmh < 0 || limit <= 0) return false;
    const double limitKmh = metric ? limit : limit * kKmhPerMph;
    const int marginMph = limitKmh <= 35 * kKmhPerMph ? 5 : 10;
    return speedKmh + 1e-9 >= limitKmh + marginMph * kKmhPerMph;
}

struct SpeedWarning {
    bool red;
    long long pendingAt;
    int previousLimit;
    bool previousMetric;

    SpeedWarning() : red(false), pendingAt(-1), previousLimit(0), previousMetric(false) {}

    bool update(long long now, double speedKmh, int limit, bool metric) {
        if (speedKmh < 0 || limit <= 0) {
            *this = SpeedWarning();
            return false;
        }
        if (limit != previousLimit || metric != previousMetric) pendingAt = -1;
        previousLimit = limit;
        previousMetric = metric;
        const bool over = isOverLimit(speedKmh, limit, metric);
        if (over == red) pendingAt = -1;
        else if (pendingAt < 0) pendingAt = now;
        else if (now - pendingAt >= 2000) {
            red = over;
            pendingAt = -1;
        }
        return red;
    }
};
} // namespace wa6trip
