// Нейро-модели (NAM) для эффектов Character и Squash.
// Модели — «слепки» настоящей педали на сетке положений ручек (TILT/AMOUNT).
// Программа выбирает ближайший слепок к положению ручек и плавно переходит между ними.
#pragma once
#include "../dsp/Modules.h"
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nam { class DSP; }

namespace ccnam {

enum Bank { Drive, Sweeten, Fuzz, Howl, Squash, NumBanks };
const char* bankName(int b);

// Набор загруженных моделей (по банку на эффект)
struct Library {
    struct Model {
        std::unique_ptr<nam::DSP> dsp;
        float tilt = 0.5f, amt = 0.5f;   // 0..1; tilt < 0 — у слепка нет ручки TILT
        float norm = 1.f;                // выравнивание громкости
        double rate = 48000.0;
        std::string name;
        Model();
        ~Model();
        Model(Model&&) noexcept;
        Model& operator=(Model&&) noexcept;
    };
    std::vector<Model> banks[NumBanks];
    std::string report;                  // что нашлось / ошибки
    int total() const { int t = 0; for (auto& b : banks) t += (int)b.size(); return t; }
    static std::shared_ptr<Library> load(const std::filesystem::path& folder);
};

// Разбор имени файла: банк и положения ручек. Возвращает false, если не похоже на слепок педали.
bool parseName(const std::string& relPath, int& bank, float& tilt, float& amt, int& tiltRaw, int& amtRaw);

// Мост частот: модель обучена на своей частоте (обычно 48 кГц), хост может быть 44.1/96 кГц
class RateBridge {
public:
    void prepare(double fsHost, double fsModel);
    void reset();
    int push(const float* x, int n, float* modelIn);     // возвращает число отсчётов на частоте модели
    void pull(const float* y, int m, float* out, int n);
    double ratio() const { return r; }
private:
    static constexpr int kSize = 16384, kMask = kSize - 1;
    double r = 1.0; bool pass = true; int D = 8;
    std::vector<float> inRing, outRing;
    long long nIn = 0, kGen = 0, nOut = 0, jOut = 0;
};

class Host : public cc::NeuralHook {
public:
    Host();
    ~Host() override;
    void prepare(double fs, int maxBlock);
    void setLibrary(std::shared_ptr<Library> lib);       // с потока интерфейса
    std::shared_ptr<Library> library() const;
    void setEnabled(bool e) { enabled.store(e); }
    bool process(int module, const cc::ModParams& p, float* L, float* R, int n) override;
    // для интерфейса: какой слепок играет в модуле (0 — Character, 1 — Texture), -1 если нет
    int activeBank(int slot) const { return active[slot].load(); }
    int activeModel(int slot) const { return activeModel_[slot].load(); }
    static int bankFor(int module, int fx);
private:
    struct Slot {
        const Library* lib = nullptr;
        RateBridge bridge; int bank = -1, cur = -1, next = -1, fade = 0; float vol = 1.f;
        float dcX = 0, dcY = 0;
        std::vector<float> in, mIn, mOut, mTmp, out;
    };
    void runModel(Library::Model& m, const float* in, float* out, int n);
    int nearest(const std::vector<Library::Model>& b, float tilt, float amt, int cur) const;
    Slot slots[2];
    std::shared_ptr<Library> lib;
    mutable std::mutex libLock;
    std::atomic<bool> enabled { true };
    std::atomic<int> active[2], activeModel_[2];
    double fs = 48000.0; int maxBlock = 512;
    static constexpr int kWarm = 2048, kFade = 1536;
};

} // namespace ccnam
