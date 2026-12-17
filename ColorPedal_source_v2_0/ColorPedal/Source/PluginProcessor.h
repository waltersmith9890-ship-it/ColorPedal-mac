#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/Engine.h"
#include "nam/NamHost.h"

// Номера 8 основных ручек (для Gesture)
enum Knob { kCharTilt, kCharAmt, kMovRate, kMovAmt, kDifTime, kDifAmt, kMix, kTexAmt, kNumKnobs };

class PedalProcessor : public juce::AudioProcessor, private juce::AsyncUpdater {
public:
    PedalProcessor();
    ~PedalProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Color Pedal"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const char* knobIds[kNumKnobs];

    // --- футсвичи и режимы (вызываются из интерфейса) ---
    void tapTempo();
    void clearTap() { clearTapReq = true; }
    float getTapPeriod() const { return tapShown.load(); }
    void captureStart() { engine.capture().startRecord(); }
    void captureStop() { engine.capture().stopRecord(); }
    void captureClear() { engine.capture().clear(); }
    int captureState() const { return (int)engine.capture().getState(); }
    bool captureIsSustain() const { return engine.capture().isSustain(); }

    // --- GESTURE: запись движения ручек в петлю ---
    void gestureToggle() { gestureToggleReq = true; }
    void gestureClearAll() { gestureClearReq = true; }
    bool isGestureRecording() const { return gestureRec.load(); }
    bool gestureActive(int k) const { return laneActive[k].load(); }
    float gestureValue(int k) const { return laneValue[k].load(); }
    bool anyGesture() const { for (auto& a : laneActive) if (a.load()) return true; return false; }

    // --- аудиофайл (для обработки звука к видео) ---
    bool loadFile(const juce::File& f);
    void setFilePlaying(bool p) { filePlaying = p && fileLoaded.load(); }
    bool isFilePlaying() const { return filePlaying.load(); }
    bool hasFile() const { return fileLoaded.load(); }
    juce::String getFileName() const { return fileName; }
    juce::File getFilePath() const { return filePath; }
    // офлайн-рендер файла через текущие настройки в WAV
    bool exportFile(const juce::File& out, std::function<void(float)> progress);

    // --- пресеты: 80 ячеек ---
    static constexpr int kNumPresets = 80;
    int currentPreset = 1;
    juce::File presetFile(int slot) const;
    bool savePreset(int slot);
    bool loadPreset(int slot);
    bool presetExists(int slot) const { return presetFile(slot).existsAsFile(); }

    static std::array<int, 4> orderFromIndex(int idx);
    static int indexFromOrder(const std::array<int, 4>& o);

    cc::EngineParams currentParams() const;

    // калибровка входа: 0 Low, 1 Medium, 2 High, 3 Very High; авто — слушает 3 секунды
    void startAutoCalibration() { calibListen = true; calibPeak = 0; calibSamples = 0; }
    bool isCalibrating() const { return calibListen.load(); }

    // состояние Gesture и темпа для пресетов
    juce::ValueTree gestureState() const;
    void restoreGestureState(const juce::ValueTree& v);
    // --- слепки NAM ---
    juce::File namFolder() const;
    void setNamFolder(const juce::File& f);
    void reloadNam();
    bool namLoading() const { return namBusy.load(); }
    juce::String namReport() const;
    int namCount(int bank) const;
    int namActiveBank(int slot) const { return namHost.activeBank(slot); }
    juce::String namActiveName(int slot) const;
    juce::String lastMidi() const {
        int v = lastMidiCode.load(); if (v == 0) return {};
        return v < 0 ? "PC " + juce::String(-v - 1) : "CC" + juce::String(v / 1000) + " = " + juce::String(v % 1000);
    }

    void bypassAll(bool on) { if (auto* pp = apvts.getParameter("bypassAll")) pp->setValueNotifyingHost(on ? 1.f : 0.f); }

private:
    void handleAsyncUpdate() override;
    void handleMidi(const juce::MidiBuffer& midi, int n);
    void setParam(const char* id, float norm);
    cc::Engine engine;
    ccnam::Host namHost;
    std::shared_ptr<ccnam::Library> uiLib; mutable std::mutex uiLibLock;
    std::atomic<bool> namBusy { false };
    std::atomic<int> pendingProgram { 0 };
    long long sampleClock = 0, lastClockTick = -1; double tickAvg = 0; int clockTicks = 0;
    std::atomic<int> lastMidiCode { 0 };
    double sr = 48000.0;
    std::atomic<float>* p[64] = {};
    std::atomic<float>* raw(const char* id) { return apvts.getRawParameterValue(id); }
    std::atomic<float>* pKnob[kNumKnobs] = {};
    std::atomic<float> *pSec[8] = {}, *pFx[4] = {}, *pOn[4] = {}, *pBypass = nullptr, *pFilter = nullptr, *pCapPost = nullptr, *pOrder = nullptr;

    // tap
    std::atomic<bool> tapReq { false }, clearTapReq { false };
    std::atomic<float> tapShown { 0.f };
    std::atomic<bool> calibListen { false }; float calibPeak = 0; int calibSamples = 0;
    float recTap = 0; float lastKnob[kNumKnobs] = {};
    std::atomic<float> *pCalib = nullptr, *pBypassAll = nullptr, *pDual[4] = {};

    // gesture
    static constexpr int kLaneRate = 100, kLaneMax = kLaneRate * 60;
    std::vector<float> lane[kNumKnobs], recBuf[kNumKnobs];
    double lanePos = 0, laneTick = 0; int laneLen = 0, recLen = 0; float recStart[kNumKnobs] = {}; bool moved[kNumKnobs] = {};
    std::atomic<bool> laneActive[kNumKnobs] {}; std::atomic<float> laneValue[kNumKnobs] {};
    std::atomic<bool> gestureToggleReq { false }, gestureClearReq { false }, gestureRec { false };
    float knobValue(int k) const;

    // файл
    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> fileBuf; double fileSr = 48000.0, filePos = 0;
    juce::SpinLock fileLock;
    std::atomic<bool> fileLoaded { false }, filePlaying { false };
    juce::String fileName; juce::File filePath;

    juce::ThreadPool loader { 1 };     // последним: при закрытии сначала дожидается загрузки

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PedalProcessor)
};
