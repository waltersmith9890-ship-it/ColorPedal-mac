#include "NamHost.h"
#include "NAM/get_dsp.h"
#include "NAM/dsp.h"
#include "NAM/model_config.h"
#include "NAM/wavenet/model.h"
#include "NAM/lstm.h"
#include "NAM/convnet.h"
#include "NAM/linear.h"
#include "NAM/container.h"
#include "NAM/sequential.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace ccnam {

const char* bankName(int b) {
    static const char* n[] = { "Drive", "Sweeten", "Fuzz", "Howl", "Squash" };
    return (b >= 0 && b < NumBanks) ? n[b] : "?";
}

Library::Model::Model() = default;
Library::Model::~Model() = default;
Library::Model::Model(Model&&) noexcept = default;
Library::Model& Library::Model::operator=(Model&&) noexcept = default;

static std::vector<std::string> tokens(const std::string& s) {
    std::vector<std::string> t; std::string cur;
    for (char ch : s) {
        if (std::isalnum((unsigned char)ch)) cur += (char)std::tolower((unsigned char)ch);
        else { if (!cur.empty()) t.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) t.push_back(cur);
    return t;
}

static bool knobToken(const std::string& t, char key, int& v) {
    if (t.size() < 2 || t[0] != key) return false;
    for (size_t i = 1; i < t.size(); ++i) if (!std::isdigit((unsigned char)t[i])) return false;
    if (t.size() > 4) return false;
    v = std::stoi(t.substr(1));
    return true;
}

bool parseName(const std::string& relPath, int& bank, float& tilt, float& amt, int& tiltRaw, int& amtRaw) {
    auto t = tokens(relPath);
    auto has = [&](const char* w) { return std::find(t.begin(), t.end(), std::string(w)) != t.end(); };
    bank = -1;
    // названия эффектов важнее цветов; цвет Yellow в модуле Texture — это Squash
    if (has("squash")) bank = Squash;
    else if (has("howl")) bank = Howl;
    else if (has("fuzz")) bank = Fuzz;
    else if (has("sweeten")) bank = Sweeten;
    else if (has("drive")) bank = Drive;
    else if (has("texture") && has("yellow")) bank = Squash;
    else if (has("blue")) bank = Howl;
    else if (has("green")) bank = Fuzz;
    else if (has("yellow")) bank = Sweeten;
    else if (has("red")) bank = Drive;
    if (bank < 0) return false;
    tiltRaw = -1; amtRaw = -1;
    for (auto& w : t) { int v; if (knobToken(w, 't', v)) tiltRaw = v; else if (knobToken(w, 'a', v)) amtRaw = v; }
    tilt = -1.f; amt = 0.5f;
    return true;
}

// Архитектуры моделей регистрируются статическими объектами внутри NAM. Если плагин собран
// через статическую библиотеку, линкер может их выбросить — поэтому регистрируем явно.
static void ensureArchitectures() {
    auto& reg = nam::ConfigParserRegistry::instance();
    auto add = [&](const char* name, nam::ConfigParserFunction f) { if (!reg.has(name)) reg.registerParser(name, std::move(f)); };
    add("WaveNet", nam::wavenet::create_config);
    add("LSTM", nam::lstm::create_config);
    add("ConvNet", nam::convnet::create_config);
    add("Linear", nam::linear::create_config);
    add("SlimmableContainer", nam::container::create_config);
    add("Sequential", nam::sequential::create_config);
}

std::shared_ptr<Library> Library::load(const std::filesystem::path& folder) {
    namespace fs = std::filesystem;
    try { ensureArchitectures(); } catch (...) {}
    auto lib = std::make_shared<Library>();
    std::ostringstream rep;
    struct Raw { int t, a; };
    std::vector<Raw> raws[NumBanks];
    std::error_code ec;
    if (!fs::exists(folder, ec)) { lib->report = "Папка не найдена"; return lib; }
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".nam") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    // Один и тот же слепок бывает в двух размерах (A2-Full и A2-Lite) — берём полный
    struct Cand { fs::path f; int bank, tr, ar; bool lite; };
    std::vector<Cand> cands;
    int skipped = 0, failed = 0;
    for (auto& f : files) {
        int bank, tr, ar; float tilt, amt;
        auto rel = fs::relative(f, folder, ec).string();
        if (!parseName(rel.empty() ? f.filename().string() : rel, bank, tilt, amt, tr, ar)) { ++skipped; continue; }
        auto t = tokens(f.stem().string());
        bool lite = std::find(t.begin(), t.end(), std::string("lite")) != t.end();
        bool dup = false;
        for (auto& c : cands) if (c.bank == bank && c.tr == tr && c.ar == ar && tr + ar > -2) {
            if (c.lite && !lite) c = { f, bank, tr, ar, lite };
            dup = true; break;
        }
        if (!dup) cands.push_back({ f, bank, tr, ar, lite });
    }
    for (auto& c : cands) {
        const auto& f = c.f; const int bank = c.bank, tr = c.tr, ar = c.ar;
        try {
            auto dsp = nam::get_dsp(f);
            if (!dsp || dsp->NumInputChannels() != 1) { ++failed; continue; }
            double rate = dsp->GetExpectedSampleRate() > 0 ? dsp->GetExpectedSampleRate() : 48000.0;
            dsp->Reset(rate, 1024);
            Model m;
            m.rate = rate;
            m.norm = dsp->HasLoudness() ? (float)dsp->GetLoudness() : -18.f;   // пока храним громкость в дБ
            m.dsp = std::move(dsp);
            m.name = f.stem().string();
            lib->banks[bank].push_back(std::move(m));
            raws[bank].push_back({ tr, ar });
        } catch (const std::exception& e) {
            ++failed;
            rep << "Ошибка: " << f.filename().string() << " — " << e.what() << "\n";
        }
    }
    // Шкала ручек как у авторов слепков: 0 или 1 — до упора влево, 5 — центр, 10 — до упора вправо
    for (int b = 0; b < NumBanks; ++b) {
        auto& bank = lib->banks[b]; if (bank.empty()) continue;
        int maxT = 0, maxA = 0;
        for (auto& r : raws[b]) { maxT = std::max(maxT, r.t); maxA = std::max(maxA, r.a); }
        auto norm = [](int v, int mx) -> float { return v < 0 ? -1.f : std::clamp(v / (float)std::max(10, mx), 0.f, 1.f); };
        std::vector<float> loud;
        for (size_t i = 0; i < bank.size(); ++i) {
            bank[i].tilt = norm(raws[b][i].t, maxT);
            float a = norm(raws[b][i].a, maxA);
            bank[i].amt = a < 0 ? 0.5f : a;
            loud.push_back(bank[i].norm);
        }
        // одна поправка громкости на весь эффект: разница уровней между положениями ручек
        // сохраняется такой же, как у настоящей педали
        std::nth_element(loud.begin(), loud.begin() + loud.size() / 2, loud.end());
        float med = loud[loud.size() / 2];
        float g = std::pow(10.f, (-18.f - med) / 20.f);
        for (auto& m : bank) m.norm = std::clamp(g, 0.01f, 30.f);
        rep << bankName(b) << ": " << bank.size() << "\n";
    }
    if (skipped) rep << "Пропущено (не понял, какой эффект): " << skipped << "\n";
    if (failed) rep << "Не загрузилось: " << failed << "\n";
    if (lib->total() == 0) rep << "Слепков не найдено\n";
    lib->report = rep.str();
    return lib;
}

// ---------------------------------------------------------------------------------
static inline float hermite(float xm1, float x0, float x1, float x2, float t) {
    float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

void RateBridge::prepare(double fsHost, double fsModel) {
    r = fsHost / fsModel;
    pass = std::abs(r - 1.0) < 1e-9;
    D = (int)std::ceil(2.0 + 3.0 * r) + 2;
    if (inRing.size() != (size_t)kSize) { inRing.assign(kSize, 0.f); outRing.assign(kSize, 0.f); }
    reset();
}
void RateBridge::reset() {
    std::fill(inRing.begin(), inRing.end(), 0.f); std::fill(outRing.begin(), outRing.end(), 0.f);
    nIn = kGen = nOut = jOut = 0;
}
int RateBridge::push(const float* x, int n, float* modelIn) {
    if (pass) { std::copy(x, x + n, modelIn); return n; }
    for (int i = 0; i < n; ++i) inRing[(size_t)(nIn++ & kMask)] = x[i];
    int m = 0;
    for (;;) {
        double t = (double)kGen * r; long long i0 = (long long)std::floor(t);
        if (i0 + 2 > nIn - 1) break;
        float f = (float)(t - (double)i0);
        auto at = [&](long long k) { return k < 0 ? 0.f : inRing[(size_t)(k & kMask)]; };
        modelIn[m++] = hermite(at(i0 - 1), at(i0), at(i0 + 1), at(i0 + 2), f);
        ++kGen;
    }
    return m;
}
void RateBridge::pull(const float* y, int m, float* out, int n) {
    if (pass) { std::copy(y, y + std::min(m, n), out); for (int i = m; i < n; ++i) out[i] = 0.f; return; }
    for (int k = 0; k < m; ++k) outRing[(size_t)(nOut++ & kMask)] = y[k];
    for (int j = 0; j < n; ++j, ++jOut) {
        double u = (double)(jOut - D) / r;
        if (u < 1.0) { out[j] = 0.f; continue; }
        long long i0 = (long long)std::floor(u);
        if (i0 + 2 > nOut - 1) { out[j] = 0.f; continue; }
        float f = (float)(u - (double)i0);
        auto at = [&](long long k) { return outRing[(size_t)(k & kMask)]; };
        out[j] = hermite(at(i0 - 1), at(i0), at(i0 + 1), at(i0 + 2), f);
    }
}

// ---------------------------------------------------------------------------------
Host::Host() { for (int i = 0; i < 2; ++i) { active[i] = -1; activeModel_[i] = -1; } }
Host::~Host() = default;

void Host::prepare(double fs_, int maxBlock_) {
    fs = fs_; maxBlock = std::max(64, maxBlock_);
    for (auto& s : slots) {
        size_t cap = (size_t)maxBlock * 8 + 64;
        s.in.assign(cap, 0.f); s.mIn.assign(cap, 0.f); s.mOut.assign(cap, 0.f); s.mTmp.assign(cap, 0.f); s.out.assign(cap, 0.f);
        s.bank = -1; s.lib = nullptr; s.cur = s.next = -1;
        s.bridge.prepare(fs, 48000.0);   // память выделяется здесь, не в аудиопотоке
    }
}

void Host::setLibrary(std::shared_ptr<Library> l) {
    std::shared_ptr<Library> old;
    { std::lock_guard<std::mutex> g(libLock); old = std::move(lib); lib = std::move(l); }
    // старая библиотека освобождается здесь, вне аудиопотока
}
std::shared_ptr<Library> Host::library() const { std::lock_guard<std::mutex> g(libLock); return lib; }

int Host::bankFor(int module, int fx) {
    if (module == 0 && fx >= 0 && fx <= 3) return fx;    // Drive, Sweeten, Fuzz, Howl
    if (module == 3 && fx == 1) return Squash;
    return -1;
}

int Host::nearest(const std::vector<Library::Model>& b, float tilt, float amt, int cur) const {
    auto dist = [&](const Library::Model& m) {
        float da = m.amt - amt, dt = m.tilt >= 0 ? (m.tilt - tilt) : 0.f;
        return std::sqrt(da * da + dt * dt);
    };
    int best = 0; float bd = 1e9f;
    for (size_t i = 0; i < b.size(); ++i) { float d = dist(b[i]); if (d < bd) { bd = d; best = (int)i; } }
    // небольшой гистерезис, чтобы на границе слепки не дёргались туда-сюда
    if (cur >= 0 && cur < (int)b.size() && cur != best && dist(b[cur]) < bd + 0.02f) return cur;
    return best;
}

void Host::runModel(Library::Model& m, const float* in, float* out, int n) {
    for (int off = 0; off < n; off += 512) {
        int k = std::min(512, n - off);
        float* ip = const_cast<float*>(in + off); float* op = out + off;
        m.dsp->process(&ip, &op, k);
        for (int i = 0; i < k; ++i) op[i] *= m.norm;
    }
}

bool Host::process(int module, const cc::ModParams& p, float* L, float* R, int n) {
    const int si = module == 0 ? 0 : 1;
    Slot& s = slots[si];
    const int b = bankFor(module, p.fx);
    auto off = [&]() { s.bank = -1; active[si] = -1; activeModel_[si] = -1; return false; };
    if (b < 0 || !enabled.load() || n > maxBlock) return off();
    std::unique_lock<std::mutex> lk(libLock, std::try_to_lock);
    if (!lk.owns_lock()) return false;                       // идёт смена библиотеки — один блок встроенным алгоритмом
    Library* lp = lib.get();
    if (!lp || lp->banks[b].empty()) return off();
    auto& bank = lp->banks[b];

    const float tilt = p.top, amt = p.amount;
    if (s.bank != b || s.lib != lp) {
        s.bank = b; s.lib = lp; s.cur = -1; s.next = nearest(bank, tilt, amt, -1); s.fade = 0;
        s.bridge.prepare(fs, bank[(size_t)s.next].rate); s.dcX = s.dcY = 0; s.vol = cc::effectVolGain(p.vol);
    } else if (s.next < 0) {
        int t = nearest(bank, tilt, amt, s.cur);
        if (t != s.cur) { s.next = t; s.fade = 0; }
    }

    // вход: моно, SENSITIVITY — уровень, который «видит» слепок (±12 дБ)
    const float g = cc::dbToGain((p.second - 0.5f) * 24.f);
    for (int i = 0; i < n; ++i) s.in[(size_t)i] = 0.5f * (L[i] + R[i]) * g;
    const int m = s.bridge.push(s.in.data(), n, s.mIn.data());

    if (s.cur >= 0) runModel(bank[(size_t)s.cur], s.mIn.data(), s.mOut.data(), m);
    else std::fill(s.mOut.begin(), s.mOut.begin() + m, 0.f);
    if (s.next >= 0) {
        // новый слепок сначала «разогревается» вхолостую, затем плавно подмешивается
        runModel(bank[(size_t)s.next], s.mIn.data(), s.mTmp.data(), m);
        for (int i = 0; i < m; ++i, ++s.fade) {
            float w = s.fade < kWarm ? 0.f : std::min(1.f, (float)(s.fade - kWarm) / kFade);
            w = w * w * (3.f - 2.f * w);
            s.mOut[(size_t)i] = s.mOut[(size_t)i] * (1.f - w) + s.mTmp[(size_t)i] * w;
        }
        if (s.fade >= kWarm + kFade) { s.cur = s.next; s.next = -1; }
    }
    s.bridge.pull(s.mOut.data(), m, s.out.data(), n);

    const float vt = cc::effectVolGain(p.vol), vk = 1.f - std::exp(-1.f / (0.03f * (float)fs));
    for (int i = 0; i < n; ++i) {
        float x = s.out[(size_t)i];
        float y = x - s.dcX + 0.9995f * s.dcY; s.dcX = x; s.dcY = y;   // убираем постоянную составляющую
        s.vol += (vt - s.vol) * vk;
        L[i] = R[i] = y * s.vol;
    }
    active[si] = b; activeModel_[si] = s.cur >= 0 ? s.cur : s.next;
    return true;
}

} // namespace ccnam
