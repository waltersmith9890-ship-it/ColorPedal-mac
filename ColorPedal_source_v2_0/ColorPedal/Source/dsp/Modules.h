// Четыре модуля по 5 эффектов. Поведение ручек — по описанию из инструкции к педали.
#pragma once
#include "Common.h"

namespace cc {

struct Ctx {
    float fs = 48000.f;
    float tapPeriod = 0.f;   // сек; 0 = темп не задан
};

struct ModParams {
    int fx = 0;            // 0..4
    float top = 0.5f;      // TILT / RATE / TIME (у Texture не используется)
    float amount = 0.5f;   // AMOUNT
    float second = 0.5f;   // SENSITIVITY / DRIFT
    float vol = 0.5f;      // EFFECT VOL (0.5 = 0 дБ)
    bool on = true;
};

// Внешний обработчик (нейро-слепки NAM). Возвращает false — тогда работает встроенный алгоритм.
struct NeuralHook {
    virtual ~NeuralHook() = default;
    virtual bool process(int module, const ModParams& p, float* L, float* R, int n) = 0;
};

inline float effectVolGain(float v) { return dbToGain((v - 0.5f) * 24.f); } // ±12 дБ

// Деления такта для синхронизации с Tap
inline float syncedDelay(float tap, float knob) {
    static const float subs[] = { 0.25f, 1.f / 3.f, 0.5f, 0.75f, 1.f };
    int i = (int)clampf(knob * 5.f, 0.f, 4.99f); return tap * subs[i];
}
inline float syncedRate(float tap, float knob) {
    static const float mult[] = { 0.25f, 0.5f, 1.f, 2.f, 3.f, 4.f };
    int i = (int)clampf(knob * 6.f, 0.f, 5.99f); return mult[i] / tap;
}

// =====================================================================================
// CHARACTER: DRIVE, SWEETEN, FUZZ, HOWL, SWELL
// =====================================================================================
class Character {
public:
    void prepare(float fs) {
        this->fs = fs;
        for (int c = 0; c < 2; ++c) {
            tiltPre[c].init(fs); tiltPost[c].init(fs);
            dcBlock[c].setLP(12.f, fs); dcBlock[c].reset();
            hp[c].highpass(70.f, 0.707f, fs); hp[c].reset();
            post[c].reset(); eqLow[c].reset(); eqPres[c].reset(); svf[c].reset();
        }
        comp.set(8.f, 140.f, fs);
        env.set(1.f, 60.f, fs); slowEnv.set(5.f, 400.f, fs);
        swellGain = 0; armed = true; prevFx = -1;
        outGain.setTime(30.f, fs); outGain.reset(1.f);
    }
    void process(float* L, float* R, int n, const ModParams& p) {
        if (p.fx != prevFx) { for (int c = 0; c < 2; ++c) { svf[c].reset(); post[c].reset(); } prevFx = p.fx; }
        // SENSITIVITY: сдвиг точки перегруза ±12 дБ (для Swell — порог срабатывания)
        const float sens = dbToGain((p.second - 0.5f) * 24.f);
        const float tilt = (p.top - 0.5f) * 2.f, a = p.amount;
        outGain.target = effectVolGain(p.vol);
        switch (p.fx) {
            case 0: { // DRIVE: ламповый перегруз — от тёплого преампа до полного овердрайва
                float g = dbToGain(lerp(0.f, 38.f, std::pow(a, 1.3f))) * sens;
                float comp = 1.f / std::max(0.35f, fastTanh(g * 0.25f) / 0.25f * 0.9f);
                for (int c = 0; c < 2; ++c) post[c].lowpass(lerp(5500.f, 11000.f, p.top), 0.6f, fs);
                for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) {
                    float* s = c ? R : L; float x = hp[c].process(s[i]);
                    // TILT до сатурации меняет и характер искажения
                    x = tiltPre[c].process(x, tilt, 7.f);
                    float y = fastTanh(g * x + 0.18f * a) - fastTanh(0.18f * a);   // асимметрия как у лампы
                    y = 0.85f * y + 0.15f * fastTanh(y * 2.f);
                    y = post[c].process(y) * comp;
                    y -= dcBlock[c].lp(y);
                    s[i] = y * outGain.next();
                }
                break;
            }
            case 1: { // SWEETEN: преамп — EQ, компрессия, мягкая сатурация
                for (int c = 0; c < 2; ++c) {
                    eqLow[c].lowShelf(140.f, lerp(1.f, 3.5f, a) - tilt * 2.f, fs);
                    eqPres[c].peak(3200.f, 0.8f, lerp(1.f, 3.f, a) + tilt * 3.f, fs);
                }
                const float ratio = lerp(1.5f, 8.f, a), thr = lerp(-14.f, -32.f, a) - 20.f * std::log10(sens);
                const float drive = lerp(1.f, 3.5f, a);
                for (int i = 0; i < n; ++i) {
                    float l = eqPres[0].process(eqLow[0].process(L[i])), r = eqPres[1].process(eqLow[1].process(R[i]));
                    float gr = comp.gain(std::max(std::fabs(l), std::fabs(r)), thr, ratio);
                    float mk = dbToGain(-(thr) * (1.f - 1.f / ratio) * 0.35f);
                    l *= gr * mk; r *= gr * mk;
                    float og = outGain.next();
                    L[i] = fastTanh(l * drive) / std::min(drive, 1.6f) * og;
                    R[i] = fastTanh(r * drive) / std::min(drive, 1.6f) * og;
                }
                break;
            }
            case 2: { // FUZZ: винтажный фузз; TILT — тон, атака и смещение (bias)
                float g = dbToGain(lerp(18.f, 52.f, a)) * sens;
                float bias = (p.top - 0.5f) * 0.9f;
                for (int c = 0; c < 2; ++c) post[c].lowpass(lerp(1800.f, 7500.f, p.top), 0.7f, fs);
                for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) {
                    float* s = c ? R : L; float x = hp[c].process(s[i]);
                    float e = slowEnvC[c] = slowEnvC[c] * 0.9995f + std::fabs(x) * 0.0005f;
                    // смещение «плывёт» от уровня — даёт задыхающуюся атаку, как у германиевого фузза
                    float b = bias * (1.f - clampf(e * 6.f, 0.f, 0.8f));
                    float v = g * x + b;
                    float y = v / std::pow(1.f + std::pow(std::fabs(v), 2.5f), 0.4f);
                    y = clampf(y, -1.f, 1.f) - b / std::pow(1.f + std::pow(std::fabs(b), 2.5f), 0.4f);
                    y = post[c].process(y);
                    y -= dcBlock[c].lp(y);
                    s[i] = y * 0.13f * outGain.next();
                }
                break;
            }
            case 3: { // HOWL: фузз с резонансным фильтром; TILT: слева — тянущиеся звуки, справа — синтовые «стабы»
                float g = dbToGain(lerp(12.f, 40.f, a)) * sens;
                float q = lerp(2.f, 12.f, a);
                float decayMs = lerp(1500.f, 70.f, p.top);
                for (int i = 0; i < n; ++i) {
                    float lvl = std::max(std::fabs(L[i]), std::fabs(R[i]));
                    float e = env.process(lvl);
                    // огибающая с регулируемым спадом
                    float k = std::exp(-1.f / (0.001f * decayMs * fs));
                    howlEnv = e > howlEnv ? e : howlEnv * k;
                    float sweep = clampf(howlEnv * 8.f, 0.f, 1.f);
                    float fc = lerp(250.f, 4200.f, sweep) * lerp(1.f, 0.6f, p.top);
                    float og = outGain.next();
                    for (int c = 0; c < 2; ++c) {
                        float* s = c ? R : L; float x = hp[c].process(s[i]);
                        float y = fastTanh(g * x);
                        svf[c].set(fc, q, fs); svf[c].process(y);
                        float z = fastTanh(svf[c].lpOut * 1.4f + svf[c].bpOut * 0.6f);
                        s[i] = z * 0.17f * og;
                    }
                }
                break;
            }
            case 4: { // SWELL: громкость нарастает от каждой ноты; AMOUNT — атака и спад
                float thr = 0.02f / sens;
                float attS = lerp(0.08f, 2.2f, a), decS = lerp(0.4f, 3.5f, a);
                float up = 1.f / (attS * fs), down = 1.f / (decS * fs);
                for (int i = 0; i < n; ++i) {
                    float lvl = std::max(std::fabs(L[i]), std::fabs(R[i]));
                    float e = env.process(lvl), s = slowEnv.process(lvl);
                    // новая нота: резкий рост огибающей над медленной
                    if (armed && e > thr && e > s * 1.8f) { swellGain = 0.f; armed = false; attacking = true; }
                    if (e < thr * 0.5f) armed = true;
                    if (!armed && e > s * 2.5f && e > thr * 2.f && swellGain > 0.6f) { swellGain = 0.f; attacking = true; }
                    if (attacking) { swellGain += up; if (swellGain >= 1.f) { swellGain = 1.f; attacking = false; } }
                    else swellGain = std::max(0.f, swellGain - (e < thr ? down : down * 0.15f));
                    float gg = swellGain * swellGain * (3.f - 2.f * swellGain);
                    float og = outGain.next();
                    L[i] *= gg * og; R[i] *= gg * og;
                }
                break;
            }
        }
    }
private:
    float fs = 48000.f; int prevFx = -1;
    Tilt tiltPre[2], tiltPost[2];
    OnePole dcBlock[2];
    Biquad hp[2], post[2], eqLow[2], eqPres[2];
    SVF svf[2];
    Compressor comp;
    EnvFollower env, slowEnv;
    float slowEnvC[2] = { 0, 0 }, howlEnv = 0, swellGain = 0; bool armed = true, attacking = false;
    Smoothed outGain;
};

// =====================================================================================
// MOVEMENT: DOUBLER, VIBRATO, PHASER, TREMOLO, PITCH
// =====================================================================================
class Movement {
public:
    void prepare(float fs) {
        this->fs = fs;
        for (int c = 0; c < 2; ++c) { dl[c].init((int)(fs * 0.25f)); for (auto& s : ap[c]) s.z = 0; fb[c] = 0; }
        outGain.setTime(30.f, fs); outGain.reset(1.f);
        rateS.setTime(80.f, fs); rateS.reset(0.5f); amtS.setTime(40.f, fs); amtS.reset(0.5f);
        hold[0] = hold[1] = 0; holdN = 0;
    }
    void process(float* L, float* R, int n, const ModParams& p, const Ctx& ctx) {
        outGain.target = effectVolGain(p.vol);
        rateS.target = p.top; amtS.target = p.amount;
        const float drift = p.second;
        switch (p.fx) {
            case 0: { // DOUBLER: двойная дорожка — от плотного дабла до короткого слэпбэка
                for (int i = 0; i < n; ++i) {
                    float r = rateS.next(), a = amtS.next();
                    float base = expMap(r, 0.009f, 0.13f) * fs;
                    // DRIFT: случайные мгновенные сдвиги высоты
                    float dn = drift * drift * 0.0045f * fs * dnoise[0].tick(2.5f + drift * 6.f, fs);
                    float dn2 = drift * drift * 0.0045f * fs * dnoise[1].tick(2.1f + drift * 5.f, fs);
                    float m = 0.0003f * fs * lfo[0].tick(0.33f, fs);
                    for (int c = 0; c < 2; ++c) dl[c].push(c ? R[i] : L[i]);
                    float dL = dl[1].read(base * 0.82f + m + dn), dR = dl[0].read(base * 1.17f - m + dn2);
                    float og = outGain.next();
                    float l = L[i], rr = R[i];
                    L[i] = (l * (1.f - 0.35f * a) + dL * a * 0.9f) * og;
                    R[i] = (rr * (1.f - 0.35f * a) + dR * a * 0.9f) * og;
                }
                break;
            }
            case 1: { // VIBRATO: от синусного вибрато до плёночного «плавания»
                for (int i = 0; i < n; ++i) {
                    float r = rateS.next(), a = amtS.next();
                    float hz = ctx.tapPeriod > 0 ? syncedRate(ctx.tapPeriod, r) : expMap(r, 0.15f, 12.f);
                    float sL = lfo[0].tick(hz, fs);
                    // DRIFT: шире стерео и форма волны уходит в случайное плёночное «плавание»
                    float ph = lfo[0].ph + 0.25f * drift; ph -= std::floor(ph);
                    float sR = std::sin(kTwoPi * ph);
                    float nzL = dnoise[0].tick(hz * 1.3f, fs), nzR = dnoise[1].tick(hz * 1.1f, fs);
                    sL = lerp(sL, nzL * 1.4f, drift * 0.8f); sR = lerp(sR, nzR * 1.4f, drift * 0.8f);
                    float depth = a * a * 0.0055f * fs, base = 0.0065f * fs;
                    for (int c = 0; c < 2; ++c) dl[c].push(c ? R[i] : L[i]);
                    float og = outGain.next();
                    L[i] = dl[0].read(base + depth * sL) * og;
                    R[i] = dl[1].read(base + depth * sR) * og;
                }
                break;
            }
            case 2: { // PHASER: AMOUNT — глубина и число ступеней от 2 до 12
                for (int i = 0; i < n; ++i) {
                    float r = rateS.next(), a = amtS.next();
                    float hz = ctx.tapPeriod > 0 ? syncedRate(ctx.tapPeriod, r) : expMap(r, 0.05f, 9.f);
                    int stages = 2 + 2 * (int)clampf(a * 5.99f, 0.f, 5.f);
                    float s = lfo[0].tick(hz, fs);
                    s = lerp(s, dnoise[0].tick(hz * 1.7f + 0.2f, fs) * 1.3f, drift * 0.7f); // DRIFT: случайность формы
                    float depth = lerp(0.35f, 1.f, a);
                    float fc = expMap(0.5f + 0.5f * s * depth, 180.f, 3800.f);
                    float t = std::tan(kPi * fc / fs), coef = (t - 1.f) / (t + 1.f);
                    float og = outGain.next();
                    for (int c = 0; c < 2; ++c) {
                        float* sp = c ? R : L; float x = sp[i];
                        float y = x + fb[c] * lerp(0.15f, 0.6f, a);
                        for (int k = 0; k < stages; ++k) y = ap[c][k].process(y, coef);
                        fb[c] = fastTanh(y);
                        sp[i] = (x + y) * 0.5f * og * 1.25f;
                    }
                }
                break;
            }
            case 3: { // TREMOLO: от мерцания комбика до рубленого квадрата
                for (int i = 0; i < n; ++i) {
                    float r = rateS.next(), a = amtS.next();
                    float hz = ctx.tapPeriod > 0 ? syncedRate(ctx.tapPeriod, r) : expMap(r, 0.4f, 16.f);
                    hz *= 1.f + drift * 0.6f * dnoise[0].tick(0.7f, fs);
                    float s = lfo[0].shape(hz, fs, clampf((a - 0.55f) * 2.2f, 0.f, 1.f));
                    s = lerp(s, dnoise[1].tick(hz, fs) * 1.5f, drift * 0.5f);
                    float depth = clampf(a * 1.1f, 0.f, 1.f);
                    float g = 1.f - depth * (0.5f - 0.5f * clampf(s, -1.f, 1.f));
                    float og = outGain.next();
                    L[i] *= g * og; R[i] *= g * og;
                }
                break;
            }
            case 4: { // PITCH: от -1 до +1 октавы; AMOUNT — смесь; DRIFT — лоу-фай
                const float win = 0.06f * fs;
                for (int i = 0; i < n; ++i) {
                    float r = rateS.next(), a = amtS.next();
                    float st = (r - 0.5f) * 24.f;
                    if (std::fabs(st) < 0.4f) st = 0.f;               // центр — без сдвига
                    float ratio = std::pow(2.f, st / 12.f);
                    for (int c = 0; c < 2; ++c) dl[c].push(c ? R[i] : L[i]);
                    pitchPh += (1.f - ratio) / win; pitchPh -= std::floor(pitchPh);
                    float p1 = pitchPh, p2 = pitchPh + 0.5f; p2 -= std::floor(p2);
                    float w1 = std::sin(kPi * p1), w2 = std::sin(kPi * p2);
                    float og = outGain.next();
                    for (int c = 0; c < 2; ++c) {
                        float y = dl[c].read(2.f + p1 * win) * w1 + dl[c].read(2.f + p2 * win) * w2;
                        // DRIFT: понижение разрешения сдвигателя (бит и частота)
                        if (drift > 0.05f) {
                            int holdLen = 1 + (int)(drift * drift * 7.f);
                            if (c == 0 && ++holdN >= holdLen) holdN = 0;
                            if (holdN == 0) { float lv = std::pow(2.f, lerp(14.f, 5.f, drift)); hold[c] = std::round(y * lv) / lv; }
                            y = hold[c];
                        }
                        float* sp = c ? R : L;
                        sp[i] = (sp[i] * (1.f - a) + y * a) * og;
                    }
                }
                break;
            }
        }
    }
private:
    float fs = 48000.f;
    DelayLine dl[2];
    Allpass1 ap[2][12];
    float fb[2] = { 0, 0 };
    Lfo lfo[2];
    SmoothNoise dnoise[2] = { SmoothNoise(11), SmoothNoise(29) };
    Smoothed outGain, rateS, amtS;
    float pitchPh = 0, hold[2] = { 0, 0 }; int holdN = 0;
};

// =====================================================================================
// DIFFUSION: CASCADE, REELS, SPACE, COLLAGE, REVERSE
// EFFECT VOL меняет только «мокрый» сигнал
// =====================================================================================
class Diffusion {
public:
    void prepare(float fs) {
        this->fs = fs;
        for (int c = 0; c < 2; ++c) {
            dl[c].init((int)(fs * 4.2f)); fbState[c] = 0;
            lpLoop[c].reset(); hpLoop[c].reset(); lpExtra[c].reset();
            col[c].assign((size_t)(fs * 4.f), 0.f);
            rev[c].assign((size_t)(fs * 2.5f), 0.f);
        }
        initReverb();
        timeS.setTime(250.f, fs); timeS.reset(0.4f);
        wetS.setTime(30.f, fs); wetS.reset(1.f);
        colW = 0; colLen = (int)(fs * 0.3f); colPos = 0; colStart = 0; revW = 0; revPh = 0;
    }
    void process(float* L, float* R, int n, const ModParams& p, const Ctx& ctx) {
        const float a = p.amount, drift = p.second;
        wetS.target = effectVolGain(p.vol);
        switch (p.fx) {
            case 0: case 1: { // CASCADE (аналог, BBD) и REELS (плёнка)
                const bool tape = p.fx == 1;
                float targetT = ctx.tapPeriod > 0 ? syncedDelay(ctx.tapPeriod, p.top) : expMap(p.top, 0.045f, 0.62f);
                timeS.target = targetT;
                float fbk = tape ? lerp(0.f, 1.08f, a) : lerp(0.f, 1.12f, a);  // до самовозбуждения
                for (int c = 0; c < 2; ++c) {
                    lpLoop[c].lowpass(tape ? lerp(4800.f, 2600.f, drift) : lerp(3000.f, 1500.f, drift), 0.6f, fs);
                    hpLoop[c].highpass(tape ? 160.f : 90.f, 0.6f, fs);
                }
                for (int i = 0; i < n; ++i) {
                    float t = timeS.next() * fs;
                    float mod;
                    if (tape) { // wow + flutter, DRIFT — нестабильность плёнки
                        mod = 0.0011f * fs * (0.4f + drift) * wow.tick(0.6f + drift * 0.5f, fs)
                            + 0.00022f * fs * (0.5f + drift) * flutter.tick(6.5f, fs)
                            + 0.002f * fs * drift * dnoise[0].tick(1.3f, fs);
                    } else {   // BBD: модуляция высоты растёт с DRIFT
                        mod = 0.0002f * fs * (0.3f + drift * 4.f) * wow.tick(0.9f, fs);
                    }
                    float og = wetS.next();
                    for (int c = 0; c < 2; ++c) {
                        float* sp = c ? R : L; float x = sp[i];
                        float d = dl[c].read(t * (c ? 1.0f : 0.985f) + mod);
                        float y = hpLoop[c].process(lpLoop[c].process(d));
                        if (tape && drift > 0.3f) { // «осыпание» повторов
                            float drop = 1.f - (drift - 0.3f) * 0.6f * (0.5f + 0.5f * dnoise[1].tick(0.8f, fs));
                            y *= drop;
                        }
                        float in = x + y * fbk;
                        in = tape ? fastTanh(in * 1.2f) / 1.2f : fastTanh(in * 0.9f) / 0.9f;
                        dl[c].push(in);
                        sp[i] = x + d * og * 0.8f;
                    }
                }
                break;
            }
            case 2: { // SPACE: реверб, плавно переходит через 5 типов от комнаты до облака
                float t = p.top;
                float size = lerp(0.25f, 1.6f, t * t);
                float rt60 = expMap(t, 0.35f, 14.f);
                float damp = lerp(7500.f, 3200.f, t) ;
                updateReverb(size, rt60, damp, drift);
                for (int i = 0; i < n; ++i) {
                    float wl, wr; reverbTick(L[i], R[i], wl, wr, drift);
                    float og = wetS.next();
                    // AMOUNT — смесь «сухой/мокрый», полностью мокрый справа
                    float dry = std::cos(a * kPi * 0.5f), wet = std::sin(a * kPi * 0.5f);
                    L[i] = L[i] * dry + wl * wet * og;
                    R[i] = R[i] * dry + wr * wet * og;
                }
                break;
            }
            case 3: { // COLLAGE: петля, которая «режет» буфер при движении TIME
                float lenS = ctx.tapPeriod > 0 ? syncedDelay(ctx.tapPeriod, p.top) : expMap(p.top, 0.025f, 1.6f);
                int newLen = std::max(64, (int)(lenS * fs));
                float fbk = lerp(0.f, 1.02f, a);
                const int N = (int)col[0].size();
                for (int i = 0; i < n; ++i) {
                    if (colPos == 0) {   // начало нового цикла: подхватываем свежий кусок, если TIME сдвинули
                        if (std::abs(newLen - colLen) > colLen / 20) colLen = newLen;
                        colStart = (colW - colLen + N) % N;
                        speed = (drift > 0.05f && rng.uni() < drift * 0.35f) ? 2.f : 1.f; // DRIFT: случайные петли x2
                    }
                    float og = wetS.next();
                    float pm = drift * 0.004f * fs * dnoise[0].tick(0.7f, fs);
                    float fade = std::min(1.f, std::min((float)colPos, (float)(colLen - colPos)) / (0.004f * fs + 1.f));
                    for (int c = 0; c < 2; ++c) {
                        float* sp = c ? R : L; float x = sp[i];
                        float rp = colStart + std::fmod(colPos * speed, (float)colLen) + pm;
                        int ri = ((int)rp % N + N) % N;
                        float y = col[c][ri] * fade;
                        // запись: вход + обратная связь — петля разрастается и эволюционирует
                        col[c][colW] = fastTanh(x + y * fbk * 0.98f);
                        sp[i] = x + y * og * 0.9f;
                    }
                    colW = (colW + 1) % N;
                    if (++colPos >= colLen) colPos = 0;
                }
                break;
            }
            case 4: { // REVERSE: задержка задом наперёд; TIME — скорость (−1…+1 октава), AMOUNT — смесь
                float spd = std::pow(2.f, (p.top - 0.5f) * 2.f);
                if (std::fabs(p.top - 0.5f) < 0.02f) spd = 1.f;
                float chunk = ctx.tapPeriod > 0 ? clampf(ctx.tapPeriod, 0.2f, 1.2f) : 0.55f;
                int CL = (int)(chunk * fs);
                const int N = (int)rev[0].size();
                for (int i = 0; i < n; ++i) {
                    float og = wetS.next();
                    float pmod = 1.f + drift * 0.03f * dnoise[0].tick(3.f, fs);
                    revPh += spd * pmod / CL; if (revPh >= 1.f) revPh -= 1.f;
                    float out[2];
                    for (int c = 0; c < 2; ++c) {
                        float acc = 0;
                        for (int h = 0; h < 2; ++h) {   // две головки со сдвигом на полпериода
                            float ph = revPh + h * 0.5f; ph -= std::floor(ph);
                            float pos = revW - ph * CL * 2.f;  // читаем назад
                            int pi = ((int)pos % N + N) % N;
                            acc += rev[c][pi] * std::sin(kPi * ph);
                        }
                        out[c] = acc * 0.75f;
                    }
                    for (int c = 0; c < 2; ++c) {
                        float* sp = c ? R : L; float x = sp[i];
                        rev[c][revW] = x + out[c] * 0.3f;
                        float dry = std::cos(a * kPi * 0.5f), wet = std::sin(a * kPi * 0.5f);
                        sp[i] = x * dry + out[c] * wet * og;
                    }
                    revW = (revW + 1) % N;
                }
                break;
            }
        }
    }
private:
    // ---------- реверб: FDN 8x8 + диффузоры ----------
    static constexpr int NL = 8;
    DelayLine fdn[NL]; float fdnLen[NL] = {}, fdnG[NL] = {}; OnePole fdnLp[NL];
    AllpassDiff inDiff[2][4];
    DelayLine pre;
    Lfo rlfo[NL];
    void initReverb() {
        for (int k = 0; k < NL; ++k) { fdn[k].init((int)(fs * 0.5f)); fdnLp[k].reset(); rlfo[k].ph = k / (float)NL; }
        const float dif[4] = { 0.0047f, 0.0036f, 0.0127f, 0.0093f };
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) inDiff[c][k].init((int)(dif[k] * fs * (c ? 1.07f : 1.f)), 0.62f);
        pre.init((int)(fs * 0.1f));
    }
    void updateReverb(float size, float rt60, float damp, float /*drift*/) {
        static const float base[NL] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0613f, 0.0717f, 0.0797f };
        for (int k = 0; k < NL; ++k) {
            fdnLen[k] = base[k] * size * fs;
            fdnG[k] = std::pow(10.f, -3.f * (fdnLen[k] / fs) / rt60);
            fdnLp[k].setLP(damp, fs);
        }
        preDelay = lerp(0.002f, 0.035f, clampf(size, 0.f, 1.f)) * fs;
    }
    void reverbTick(float l, float r, float& ol, float& orr, float drift) {
        pre.push((l + r) * 0.5f);
        float in = pre.read(std::max(1.f, preDelay));
        float il = in, ir = in;
        for (int k = 0; k < 4; ++k) { il = inDiff[0][k].process(il); ir = inDiff[1][k].process(ir); }
        float o[NL];
        for (int k = 0; k < NL; ++k) {
            float m = drift * 0.0016f * fs * rlfo[k].tick(0.3f + 0.11f * k, fs) + 0.0002f * fs * rlfo[k].tick(0.5f, fs) * 0.f;
            o[k] = fdnLp[k].lp(fdn[k].read(fdnLen[k] + m)) * fdnG[k];
        }
        // матрица Хаусхолдера
        float sum = 0; for (int k = 0; k < NL; ++k) sum += o[k];
        sum *= 2.f / NL;
        for (int k = 0; k < NL; ++k) {
            float inj = (k & 1) ? ir : il;
            fdn[k].push(o[k] - sum + inj * 0.5f);
        }
        ol = (o[0] + o[2] + o[4] + o[6]) * 0.6f;
        orr = (o[1] + o[3] + o[5] + o[7]) * 0.6f;
    }
    float preDelay = 100;

    float fs = 48000.f;
    DelayLine dl[2];
    float fbState[2] = { 0, 0 };
    Biquad lpLoop[2], hpLoop[2], lpExtra[2];
    Lfo wow, flutter;
    SmoothNoise dnoise[2] = { SmoothNoise(5), SmoothNoise(17) };
    Smoothed timeS, wetS;
    std::vector<float> col[2], rev[2];
    int colW = 0, colLen = 1000, colPos = 0, colStart = 0, revW = 0;
    float revPh = 0, speed = 1.f;
    Rng rng { 99 };
};

// =====================================================================================
// TEXTURE: FILTER, SQUASH, CASSETTE, BROKEN, INTERFERENCE (только AMOUNT)
// =====================================================================================
class Texture {
public:
    int filterStyle = 0; // 0 TILT, 1 LPF, 2 HPF
    void prepare(float fs) {
        this->fs = fs;
        for (int c = 0; c < 2; ++c) { svf[c].reset(); svf2[c].reset(); dl[c].init((int)(fs * 0.2f)); lp[c].reset(); hp[c].reset(); hold[c] = 0; }
        comp.set(2.f, 90.f, fs);
        outGain.setTime(30.f, fs); outGain.reset(1.f);
        amtS.setTime(40.f, fs); amtS.reset(0.5f);
        brkPh = 0; brkT = 0; dropT = 0;
    }
    void process(float* L, float* R, int n, const ModParams& p) {
        outGain.target = effectVolGain(p.vol);
        amtS.target = p.amount;
        switch (p.fx) {
            case 0: { // FILTER
                for (int i = 0; i < n; ++i) {
                    float a = amtS.next(), og = outGain.next();
                    for (int c = 0; c < 2; ++c) {
                        float* s = c ? R : L; float x = s[i], y = x;
                        if (filterStyle == 0) {          // TILT: влево режет верх, вправо — низ, центр ровно
                            float t = (a - 0.5f) * 2.f;
                            if (t < -0.01f) { svf[c].set(expMap(1.f + t, 250.f, 20000.f), 0.75f, fs); svf[c].process(x); y = svf[c].lpOut; }
                            else if (t > 0.01f) { svf[c].set(expMap(t, 20.f, 3500.f), 0.75f, fs); svf[c].process(x); y = svf[c].hpOut; }
                        } else if (filterStyle == 1) {   // LPF
                            svf[c].set(expMap(a, 150.f, 20000.f), 1.1f, fs); svf[c].process(x); y = svf[c].lpOut;
                        } else {                          // HPF
                            svf[c].set(expMap(a, 20.f, 5000.f), 1.1f, fs); svf[c].process(x); y = svf[c].hpOut;
                        }
                        s[i] = y * og;
                    }
                }
                break;
            }
            case 1: { // SQUASH: тяжёлый компрессор, ближе к максимуму — перегруз
                for (int i = 0; i < n; ++i) {
                    float a = amtS.next(), og = outGain.next();
                    float thr = lerp(-8.f, -42.f, a), ratio = lerp(3.f, 20.f, a);
                    float g = comp.gain(std::max(std::fabs(L[i]), std::fabs(R[i])), thr, ratio, 4.f);
                    float mk = dbToGain(-thr * (1.f - 1.f / ratio) * 0.7f);
                    float drv = 1.f + clampf((a - 0.7f) / 0.3f, 0.f, 1.f) * 5.f;
                    L[i] = fastTanh(L[i] * g * mk * drv) / std::min(drv, 1.5f) * og;
                    R[i] = fastTanh(R[i] * g * mk * drv) / std::min(drv, 1.5f) * og;
                }
                break;
            }
            case 2: { // CASSETTE: сатурация, компрессия, фильтры, вау-флаттер
                float a = p.amount;
                for (int c = 0; c < 2; ++c) { lp[c].lowpass(expMap(1.f - a, 3200.f, 17000.f), 0.6f, fs); hp[c].highpass(lerp(25.f, 140.f, a), 0.6f, fs); }
                for (int i = 0; i < n; ++i) {
                    float og = outGain.next();
                    float wow = 0.0018f * fs * a * a * wowL.tick(0.55f, fs) + 0.0012f * fs * a * dn[0].tick(0.9f, fs);
                    float flut = 0.00018f * fs * a * flutL.tick(7.3f, fs) + 0.0001f * fs * a * dn[1].tick(14.f, fs);
                    float hiss = (rng.bi() * 0.5f + rng.bi() * 0.5f) * dbToGain(lerp(-96.f, -62.f, a));
                    float drv = lerp(1.f, 4.5f, a);
                    // редкие «провалы» плёнки на больших значениях
                    float drop = 1.f;
                    if (a > 0.6f) { dropT -= 1.f / fs; if (dropT <= 0 && rng.uni() < 0.00002f * a) dropT = rand01() * 0.12f; if (dropT > 0) drop = 0.35f; }
                    for (int c = 0; c < 2; ++c) {
                        float* s = c ? R : L;
                        dl[c].push(s[i]);
                        float y = dl[c].read(0.006f * fs + wow + flut * (c ? 1.1f : 1.f));
                        y = fastTanh(y * drv) / std::min(drv, 1.7f);
                        y = hp[c].process(lp[c].process(y)) + hiss;
                        s[i] = y * drop * og;
                    }
                }
                break;
            }
            case 3: { // BROKEN: периодические провалы высоты + АМ и ЧМ, как у умирающей техники
                for (int i = 0; i < n; ++i) {
                    float a = amtS.next(), og = outGain.next();
                    float period = lerp(2.6f, 0.45f, a);
                    brkT += 1.f / fs;
                    if (brkT > period * (0.7f + 0.6f * rand01Hold)) { brkT = 0; brkPh = 1.f; rand01Hold = rng.uni(); }
                    // провал: задержка растёт → высота падает, потом возвращается
                    brkPh = std::max(0.f, brkPh - 1.f / (lerp(0.45f, 0.25f, a) * fs));
                    float curve = brkPh > 0 ? std::sin(kPi * (1.f - brkPh)) : 0.f;
                    float d = 0.004f * fs + curve * a * 0.022f * fs + a * 0.0015f * fs * dn[0].tick(5.f + a * 10.f, fs);
                    float am = 1.f - a * 0.55f * (0.5f + 0.5f * dn[1].tick(3.f + a * 9.f, fs)) - curve * a * 0.3f;
                    for (int c = 0; c < 2; ++c) {
                        float* s = c ? R : L; dl[c].push(s[i]);
                        s[i] = dl[c].read(d) * am * og;
                    }
                }
                break;
            }
            case 4: { // INTERFERENCE: помехи связи и радио — с ростом AMOUNT меняются типы и сила
                for (int i = 0; i < n; ++i) {
                    float a = amtS.next(), og = outGain.next();
                    float zone = a * 4.f;
                    float stat = clampf(1.f - std::fabs(zone - 0.5f), 0.f, 1.f) + clampf(zone - 2.5f, 0.f, 1.f) * 0.6f;       // шипение эфира
                    float crush = clampf(1.f - std::fabs(zone - 1.6f) * 0.8f, 0.f, 1.f);                                      // цифра
                    float gsm = clampf(1.f - std::fabs(zone - 2.7f) * 0.9f, 0.f, 1.f);                                        // «телефонный» треск
                    float glitch = clampf(zone - 3.f, 0.f, 1.f);                                                             // заикания
                    // всплески эфира
                    float burst = 0.5f + 0.5f * dn[0].tick(1.5f + a * 6.f, fs); burst = burst * burst;
                    float noise = rng.bi() * stat * burst * lerp(0.01f, 0.12f, a);
                    // GSM: пачки импульсов 217 Гц
                    gsmPh += 217.f / fs; if (gsmPh >= 1.f) gsmPh -= 1.f;
                    float gsmGate = (dn[1].tick(0.9f, fs) > 0.1f) ? 1.f : 0.f;
                    float buzz = (gsmPh < 0.12f ? rng.bi() : 0.f) * gsm * gsmGate * 0.18f * a;
                    // стоп-кадр / заикание
                    if (glitch > 0 && stutLeft <= 0 && rng.uni() < 0.00008f * glitch) { stutLeft = (int)((0.04f + rng.uni() * 0.15f) * fs); stutLen = (int)((0.01f + rng.uni() * 0.05f) * fs); stutPos = 0; }
                    for (int c = 0; c < 2; ++c) {
                        float* s = c ? R : L; float x = s[i];
                        dl[c].push(x);
                        if (stutLeft > 0) x = dl[c].at(stutLen - (stutPos % stutLen) + 1);
                        if (crush > 0.02f) {
                            int holdLen = 1 + (int)(crush * crush * 14.f);
                            if (c == 0 && ++holdN >= holdLen) holdN = 0;
                            if (holdN == 0) { float lv = std::pow(2.f, lerp(12.f, 4.f, crush)); hold[c] = std::round(x * lv) / lv; }
                            x = lerp(x, hold[c], clampf(crush * 1.5f, 0.f, 1.f));
                        }
                        // радио: полоса как у приёмника
                        svf2[c].set(lerp(2500.f, 1300.f, stat * a), 0.9f, fs); svf2[c].process(x);
                        x = lerp(x, svf2[c].bpOut * 2.2f, stat * a * 0.7f);
                        s[i] = (x + noise + buzz) * og;
                    }
                    if (stutLeft > 0) { --stutLeft; ++stutPos; }
                }
                break;
            }
        }
    }
private:
    float rand01() { return rng.uni(); }
    float fs = 48000.f;
    SVF svf[2], svf2[2];
    Biquad lp[2], hp[2];
    DelayLine dl[2];
    Compressor comp;
    Lfo wowL, flutL;
    SmoothNoise dn[2] = { SmoothNoise(3), SmoothNoise(41) };
    Rng rng { 777 };
    Smoothed outGain, amtS;
    float brkPh = 0, brkT = 0, dropT = 0, rand01Hold = 0.5f, gsmPh = 0, hold[2] = { 0, 0 };
    int holdN = 0, stutLeft = 0, stutLen = 1, stutPos = 0;
};

} // namespace cc
