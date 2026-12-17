// Движок: 4 модуля в любом порядке, MIX, выходной уровень, Capture (лупер/сустейнер), Tap.
#pragma once
#include "Modules.h"
#include <array>
#include <atomic>

namespace cc {

struct EngineParams {
    ModParams mod[4];                 // 0 Character, 1 Movement, 2 Diffusion, 3 Texture
    std::array<int, 4> order { 0, 1, 2, 3 };
    float mix = 1.f;                  // 0 сухой … 1 только эффект
    float outLevel = 0.5f;            // 0.5 = 0 дБ
    bool bypass = false;
    int filterStyle = 0;
    bool capturePost = true;
    bool trails = false;              // BYPASS с хвостами: эхо и реверб дозвучивают после выключения
    float gate = 0.35f;               // шумодав на входе: 0 — выкл, дальше порог от -80 до -40 дБ
};

// CAPTURE: до 30 с. Короткие петли — «сустейн» с перекрёстными затуханиями, длинные — лупер.
class Capture {
public:
    enum State { Idle, Recording, Playing };
    void prepare(float fs) { this->fs = fs; for (auto& b : buf) b.assign((size_t)(fs * 30.f) + 8, 0.f); state = Idle; len = 0; pos = 0; }
    void startRecord() { recReq.store(true); }
    void stopRecord() { stopReq.store(true); }
    void clear() { clearReq.store(true); }
    State getState() const { return state; }
    bool isSustain() const { return len > 0 && len < (int)(fs * 1.5f); }
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) {
        if (clearReq.exchange(false)) { state = Idle; len = 0; }
        if (recReq.exchange(false)) { state = Recording; len = 0; recFade = 0; }
        if (stopReq.exchange(false) && state == Recording) { state = len > (int)(fs * 0.05f) ? Playing : Idle; pos = 0; }
        const int maxLen = (int)buf[0].size() - 4;
        for (int i = 0; i < n; ++i) {
            if (state == Recording) {
                if (len < maxLen) { buf[0][len] = inL[i]; buf[1][len] = inR[i]; ++len; }
                else { state = Playing; pos = 0; }
                outL[i] = outR[i] = 0;
            } else if (state == Playing && len > 0) {
                float l, r;
                if (isSustain()) {   // две головки со сдвигом на половину петли и окнами Ханна — непрерывный «пэд»
                    float p1 = (float)pos / len, p2 = p1 + 0.5f; if (p2 >= 1.f) p2 -= 1.f;
                    float w1 = std::sin(kPi * p1), w2 = std::sin(kPi * p2);
                    int i1 = pos, i2 = (int)(p2 * len);
                    l = buf[0][i1] * w1 + buf[0][i2] * w2; r = buf[1][i1] * w1 + buf[1][i2] * w2;
                    l *= 0.85f; r *= 0.85f;
                } else {             // лупер с короткой склейкой на стыке
                    int xf = std::min((int)(0.015f * fs), len / 4);
                    l = buf[0][pos]; r = buf[1][pos];
                    if (pos > len - xf) { float t = (float)(pos - (len - xf)) / xf; int j = pos - (len - xf); l = l * (1 - t) + buf[0][j] * t; r = r * (1 - t) + buf[1][j] * t; }
                }
                outL[i] = l; outR[i] = r;
                if (++pos >= len) pos = 0;
            } else outL[i] = outR[i] = 0;
        }
    }
    float progress() const { return len > 0 ? (float)pos / len : 0.f; }
private:
    float fs = 48000.f; std::vector<float> buf[2]; State state = Idle; int len = 0, pos = 0; float recFade = 0;
    std::atomic<bool> recReq { false }, stopReq { false }, clearReq { false };
};

class Engine {
public:
    void prepare(float fs, int maxBlock) {
        ctx.fs = fs;
        ch.prepare(fs); mv.prepare(fs); df.prepare(fs); tx.prepare(fs); cap.prepare(fs);
        dryL.assign(maxBlock, 0); dryR.assign(maxBlock, 0); cL.assign(maxBlock, 0); cR.assign(maxBlock, 0); bArr.assign(maxBlock, 1.f);
        gateEnv.set(0.5f, 60.f, fs); gateAtt = 1.f - std::exp(-1.f / (0.001f * fs)); gateRel = 1.f - std::exp(-1.f / (0.12f * fs)); gateGain = 1.f; gateHold = 0;
        mixS.setTime(30.f, fs); mixS.reset(1.f); outS.setTime(30.f, fs); outS.reset(1.f); byS.setTime(15.f, fs); byS.reset(1.f);
    }
    // Tap tempo: среднее последних нажатий
    void tap(double nowSec) {
        if (lastTap > 0 && nowSec - lastTap < 2.0 && nowSec - lastTap > 0.08) {
            float d = (float)(nowSec - lastTap);
            tapAvg = tapAvg > 0 ? tapAvg * 0.5f + d * 0.5f : d;
            ctx.tapPeriod = tapAvg;
        }
        lastTap = nowSec;
    }
    void clearTap() { ctx.tapPeriod = 0; tapAvg = 0; lastTap = -1; }
    float tapPeriod() const { return ctx.tapPeriod; }
    Capture& capture() { return cap; }
    const Capture& capture() const { return cap; }
    void setTapPeriod(float sec) { ctx.tapPeriod = sec; tapAvg = sec; }
    NeuralHook* neural = nullptr;      // слепки NAM (если загружены)

    void process(float* L, float* R, int n, const EngineParams& p) {
        tx.filterStyle = p.filterStyle;
        // ШУМОДАВ: глушит фон датчиков и шум между нотами, хвосты эха и реверба не трогает
        if (p.gate > 0.01f) {
            const float thr = dbToGain(lerp(-80.f, -40.f, p.gate)), open = thr * 1.6f;
            for (int i = 0; i < n; ++i) {
                float lvl = std::max(std::fabs(L[i]), std::fabs(R[i]));
                float e = gateEnv.process(lvl);
                if (e > open) gateHold = (int)(0.08f * ctx.fs); else if (gateHold > 0) --gateHold;
                float target = (e > thr || gateHold > 0) ? 1.f : 0.f;
                gateGain += (target - gateGain) * (target > gateGain ? gateAtt : gateRel);
                L[i] *= gateGain; R[i] *= gateGain;
            }
        }
        for (int i = 0; i < n; ++i) { dryL[i] = L[i]; dryR[i] = R[i]; }
        mixS.target = p.mix; outS.target = dbToGain((p.outLevel - 0.5f) * 24.f); byS.target = p.bypass ? 0.f : 1.f;
        for (int i = 0; i < n; ++i) bArr[i] = byS.next();
        // с хвостами: на эффекты перестаёт поступать звук, но то, что уже звучит, дозвучивает
        if (p.trails) for (int i = 0; i < n; ++i) { L[i] *= bArr[i]; R[i] *= bArr[i]; }
        // CAPTURE до эффектов: запись входа, петля идёт через эффекты вместе с живым звуком
        if (!p.capturePost) { cap.process(L, R, cL.data(), cR.data(), n); for (int i = 0; i < n; ++i) { L[i] += cL[i]; R[i] += cR[i]; } }
        for (int k = 0; k < 4; ++k) {
            int m = p.order[k]; const ModParams& mp = p.mod[m];
            if (!mp.on) continue;
            switch (m) {
                case 0: if (!(neural && neural->process(0, mp, L, R, n))) ch.process(L, R, n, mp); break;
                case 1: mv.process(L, R, n, mp, ctx); break;
                case 2: df.process(L, R, n, mp, ctx); break;
                case 3: if (!(neural && neural->process(3, mp, L, R, n))) tx.process(L, R, n, mp); break;
            }
        }
        for (int i = 0; i < n; ++i) {
            float m = mixS.next(), o = outS.next(), b = bArr[i];
            float wl = (dryL[i] * (1 - m) + L[i] * m) * o, wr = (dryR[i] * (1 - m) + R[i] * m) * o;
            if (p.trails) { wl = wl * b + (dryL[i] + L[i] * m * o) * (1 - b); wr = wr * b + (dryR[i] + R[i] * m * o) * (1 - b); L[i] = softLimit(wl); R[i] = softLimit(wr); continue; }
            // мягкий предел у потолка — как «мягкое ограничение» всей цепочки
            wl = softLimit(wl); wr = softLimit(wr);
            L[i] = dryL[i] * (1 - b) + wl * b; R[i] = dryR[i] * (1 - b) + wr * b;
        }
        // CAPTURE после эффектов (по умолчанию): записывает уже обработанный звук и играет поверх
        if (p.capturePost) { cap.process(L, R, cL.data(), cR.data(), n); for (int i = 0; i < n; ++i) { L[i] = softLimit(L[i] + cL[i]); R[i] = softLimit(R[i] + cR[i]); } }
    }
private:
    static float softLimit(float x) { const float t = 0.8f; float a = std::fabs(x); if (a <= t) return x; float y = t + (1 - t) * fastTanh((a - t) / (1 - t)); return x < 0 ? -y : y; }
    Ctx ctx;
    Character ch; Movement mv; Diffusion df; Texture tx; Capture cap;
    std::vector<float> dryL, dryR, cL, cR, bArr;
    Smoothed mixS, outS, byS;
    double lastTap = -1; float tapAvg = 0;
    EnvFollower gateEnv; float gateGain = 1.f, gateAtt = 0.1f, gateRel = 0.001f; int gateHold = 0;
};

} // namespace cc
