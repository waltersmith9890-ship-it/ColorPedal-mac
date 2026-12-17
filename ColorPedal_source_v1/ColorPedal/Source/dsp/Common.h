// Общие блоки DSP: фильтры, линии задержки, LFO, огибающие, сатурация.
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstdint>

namespace cc {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float expMap(float t, float lo, float hi) { return lo * std::pow(hi / lo, clampf(t, 0.f, 1.f)); }
inline float softClip(float x) { return std::tanh(x); }
inline float fastTanh(float x) {
    if (x > 4.97f) return 1.f;
    if (x < -4.97f) return -1.f;
    float x2 = x * x;
    return x * (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}

struct Rng {
    uint32_t s = 0x12345678u;
    explicit Rng(uint32_t seed = 0x12345678u) : s(seed ? seed : 1u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (next() >> 8) * (1.0f / 16777216.0f); }      // 0..1
    float bi() { return uni() * 2.f - 1.f; }                            // -1..1
};

// Плавное изменение параметра (против щелчков)
struct Smoothed {
    float cur = 0, target = 0, coef = 0.001f;
    void setTime(float ms, float fs) { coef = 1.f - std::exp(-1.f / (0.001f * ms * fs)); }
    void reset(float v) { cur = target = v; }
    float next() { cur += (target - cur) * coef; return cur; }
};

struct OnePole {
    float a = 1, z = 0;
    void setLP(float fc, float fs) { a = 1.f - std::exp(-kTwoPi * clampf(fc, 5.f, fs * 0.49f) / fs); }
    float lp(float x) { z += a * (x - z); return z; }
    float hp(float x) { return x - lp(x); }
    void reset() { z = 0; }
};

// Биквад по Р. Бристоу-Джонсону
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float process(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void setCoefs(float B0, float B1, float B2, float A0, float A1, float A2) { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
    void lowpass(float f, float q, float fs) { float w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), al = std::sin(w) / (2 * q); setCoefs((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
    void highpass(float f, float q, float fs) { float w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), al = std::sin(w) / (2 * q); setCoefs((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
    void bandpass(float f, float q, float fs) { float w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), al = std::sin(w) / (2 * q); setCoefs(al, 0, -al, 1 + al, -2 * c, 1 - al); }
    void peak(float f, float q, float db, float fs) { float A = std::pow(10.f, db / 40.f), w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), al = std::sin(w) / (2 * q); setCoefs(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); }
    void lowShelf(float f, float db, float fs) { float A = std::pow(10.f, db / 40.f), w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), s = std::sin(w), al = s / 2 * std::sqrt(2.f), sa = 2 * std::sqrt(A) * al;
        setCoefs(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa), (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa); }
    void highShelf(float f, float db, float fs) { float A = std::pow(10.f, db / 40.f), w = kTwoPi * clampf(f, 10, fs * .49f) / fs, c = std::cos(w), s = std::sin(w), al = s / 2 * std::sqrt(2.f), sa = 2 * std::sqrt(A) * al;
        setCoefs(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa), (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa); }
};

// Фильтр переменного состояния (Чемберлин/Саймон), устойчивый при модуляции
struct SVF {
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    float lpOut = 0, bpOut = 0, hpOut = 0;
    void set(float fc, float q, float fs) {
        g = std::tan(kPi * clampf(fc, 10.f, fs * 0.45f) / fs); k = 1.f / std::max(q, 0.3f);
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void process(float x) {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        lpOut = v2; bpOut = v1; hpOut = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0; }
};

// Наклон АЧХ вокруг 800 Гц: t от -1 (темнее) до +1 (ярче)
struct Tilt {
    OnePole lp;
    void init(float fs) { lp.setLP(800.f, fs); lp.reset(); }
    float process(float x, float t, float maxDb = 9.f) {
        float lo = lp.lp(x), hi = x - lo;
        return lo * dbToGain(-t * maxDb) + hi * dbToGain(t * maxDb);
    }
};

// Кольцевая линия задержки с кубической интерполяцией
struct DelayLine {
    std::vector<float> buf; int w = 0, mask = 0;
    void init(int maxSamples) { int n = 1; while (n < maxSamples + 4) n <<= 1; buf.assign(n, 0.f); mask = n - 1; w = 0; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); }
    void push(float x) { buf[w] = x; w = (w + 1) & mask; }
    float at(int i) const { return buf[(w - 1 - i) & mask]; }       // i сэмплов назад (0 = последний)
    float read(float d) const {                                       // дробная задержка в сэмплах (>=1)
        d = clampf(d, 1.f, (float)mask - 4.f);
        int i = (int)d; float f = d - i;
        float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
        float c0 = y1, c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }
    int size() const { return mask + 1; }
};

struct Allpass1 { // фазовращатель первого порядка
    float z = 0;
    float process(float x, float a) { float y = -a * x + z; z = x + a * y; return y; }
};

struct AllpassDiff { // диффузор Шрёдера
    DelayLine d; int len = 1; float g = 0.6f;
    void init(int n, float gg) { d.init(n + 4); len = n; g = gg; }
    float process(float x, float mod = 0) { float v = d.read((float)len + mod); float w = x + g * v; d.push(w); return v - g * w; }
};

struct Lfo {
    float ph = 0;
    float tick(float hz, float fs) { ph += hz / fs; if (ph >= 1.f) ph -= 1.f; return std::sin(kTwoPi * ph); }
    float shape(float hz, float fs, float squareness) { // синус → квадрат
        float s = tick(hz, fs); float k = 1.f + squareness * 30.f; return fastTanh(s * k) / fastTanh(k);
    }
};

// Плавный случайный сигнал (для «дрейфа», плёнки)
struct SmoothNoise {
    Rng r; float a = 0, b = 0, ph = 1;
    explicit SmoothNoise(uint32_t seed = 7) : r(seed) {}
    float tick(float hz, float fs) {
        ph += hz / fs;
        if (ph >= 1.f) { ph -= 1.f; a = b; b = r.bi(); }
        float t = ph * ph * (3 - 2 * ph); return a + (b - a) * t;
    }
};

struct EnvFollower {
    float env = 0, att = 0, rel = 0;
    void set(float attMs, float relMs, float fs) { att = std::exp(-1.f / (0.001f * attMs * fs)); rel = std::exp(-1.f / (0.001f * relMs * fs)); }
    float process(float x) { float a = std::fabs(x); float c = a > env ? att : rel; env = a + c * (env - a); return env; }
};

// Компрессор (общий для двух каналов)
struct Compressor {
    float env = 0, attC = 0, relC = 0;
    void set(float attMs, float relMs, float fs) { attC = std::exp(-1.f / (0.001f * attMs * fs)); relC = std::exp(-1.f / (0.001f * relMs * fs)); }
    // возвращает усиление
    float gain(float level, float threshDb, float ratio, float kneeDb = 6.f) {
        float c = level > env ? attC : relC; env = level + c * (env - level);
        float db = 20.f * std::log10(env + 1e-9f), over = db - threshDb, gr;
        if (over < -kneeDb / 2) gr = 0;
        else if (over > kneeDb / 2) gr = over * (1.f - 1.f / ratio);
        else { float t = over + kneeDb / 2; gr = (1.f - 1.f / ratio) * t * t / (2 * kneeDb); }
        return dbToGain(-gr);
    }
};

} // namespace cc
