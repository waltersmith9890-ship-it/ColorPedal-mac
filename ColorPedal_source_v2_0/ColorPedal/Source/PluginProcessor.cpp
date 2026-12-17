#include "PluginProcessor.h"
#include "PluginEditor.h"

const char* PedalProcessor::knobIds[kNumKnobs] = { "charTilt", "charAmt", "movRate", "movAmt", "difTime", "difAmt", "mix", "texAmt" };
static const char* secIds[8] = { "charSens", "charVol", "movDrift", "movVol", "difDrift", "difVol", "outLevel", "texVol" };
static const char* fxIds[4] = { "charFx", "movFx", "difFx", "texFx" };
static const char* onIds[4] = { "charOn", "movOn", "difOn", "texOn" };

juce::AudioProcessorValueTreeState::ParameterLayout PedalProcessor::createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto f = [&](const char* id, const char* name, float def) { l.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, NormalisableRange<float>(0.f, 1.f), def)); };
    f("charTilt", "Tilt", 0.5f); f("charAmt", "Character Amount", 0.3f);
    f("movRate", "Rate", 0.4f); f("movAmt", "Movement Amount", 0.4f);
    f("difTime", "Time", 0.45f); f("difAmt", "Diffusion Amount", 0.35f);
    f("mix", "Mix", 1.0f); f("texAmt", "Texture Amount", 0.5f);
    f("charSens", "Sensitivity", 0.5f); f("charVol", "Character Effect Vol", 0.5f);
    f("movDrift", "Movement Drift", 0.0f); f("movVol", "Movement Effect Vol", 0.5f);
    f("difDrift", "Diffusion Drift", 0.0f); f("difVol", "Diffusion Effect Vol", 0.5f);
    f("outLevel", "Output Level", 0.5f); f("texVol", "Texture Effect Vol", 0.5f);
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "charFx", 1 }, "Character", StringArray { "Drive", "Sweeten", "Fuzz", "Howl", "Swell" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "movFx", 1 }, "Movement", StringArray { "Doubler", "Vibrato", "Phaser", "Tremolo", "Pitch" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "difFx", 1 }, "Diffusion", StringArray { "Cascade", "Reels", "Space", "Collage", "Reverse" }, 2));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "texFx", 1 }, "Texture", StringArray { "Filter", "Squash", "Cassette", "Broken", "Interference" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "charOn", 1 }, "Character On", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "movOn", 1 }, "Movement On", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "difOn", 1 }, "Diffusion On", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "texOn", 1 }, "Texture On", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "bypass", 1 }, "Bypass", false));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "filterStyle", 1 }, "Filter Style", StringArray { "Tilt", "Lowpass", "Highpass" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "capturePost", 1 }, "Capture Post-FX", true));
    l.add(std::make_unique<AudioParameterInt>(ParameterID { "order", 1 }, "Module Order", 0, 23, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "calib", 1 }, "Input Level", StringArray { "Low", "Medium", "High", "Very High" }, 1));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "bypassAll", 1 }, "Bypass All", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "namOn", 1 }, "NAM Captures", true));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { "bypassMode", 1 }, "Bypass Mode", StringArray { "Buffered", "Trails" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { "gate", 1 }, "Noise Gate", NormalisableRange<float>(0.f, 1.f), 0.35f));
    // DUAL BYPASS: какие модули выключает футсвич BYPASS
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "dualChar", 1 }, "Bypass Switch: Character", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "dualMov", 1 }, "Bypass Switch: Movement", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "dualDif", 1 }, "Bypass Switch: Diffusion", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { "dualTex", 1 }, "Bypass Switch: Texture", true));
    return l;
}

PedalProcessor::PedalProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
    for (int k = 0; k < kNumKnobs; ++k) pKnob[k] = apvts.getRawParameterValue(knobIds[k]);
    for (int k = 0; k < 8; ++k) pSec[k] = apvts.getRawParameterValue(secIds[k]);
    for (int k = 0; k < 4; ++k) { pFx[k] = apvts.getRawParameterValue(fxIds[k]); pOn[k] = apvts.getRawParameterValue(onIds[k]); }
    pBypass = apvts.getRawParameterValue("bypass"); pFilter = apvts.getRawParameterValue("filterStyle");
    pCapPost = apvts.getRawParameterValue("capturePost"); pOrder = apvts.getRawParameterValue("order");
    pCalib = apvts.getRawParameterValue("calib"); pBypassAll = apvts.getRawParameterValue("bypassAll");
    { const char* d[4] = { "dualChar", "dualMov", "dualDif", "dualTex" }; for (int k = 0; k < 4; ++k) pDual[k] = apvts.getRawParameterValue(d[k]); }
    formats.registerBasicFormats();
    engine.neural = &namHost;
    reloadNam();
    for (int k = 0; k < kNumKnobs; ++k) { lane[k].assign(kLaneMax, 0.f); recBuf[k].assign(kLaneMax, 0.f); }
}

bool PedalProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    auto out = layouts.getMainOutputChannelSet(), in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return in == out || in == juce::AudioChannelSet::mono() || in.isDisabled();
}

PedalProcessor::~PedalProcessor() { cancelPendingUpdate(); loader.removeAllJobs(true, 20000); }

void PedalProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sr = sampleRate;
    engine.prepare((float)sampleRate, juce::jmax(512, samplesPerBlock));
    namHost.prepare(sampleRate, 512);
}

std::array<int, 4> PedalProcessor::orderFromIndex(int idx) {
    std::array<int, 4> o { 0, 1, 2, 3 };
    for (int i = 0; i < juce::jlimit(0, 23, idx); ++i) std::next_permutation(o.begin(), o.end());
    return o;
}
int PedalProcessor::indexFromOrder(const std::array<int, 4>& target) {
    std::array<int, 4> o { 0, 1, 2, 3 };
    for (int i = 0; i < 24; ++i) { if (o == target) return i; std::next_permutation(o.begin(), o.end()); }
    return 0;
}

float PedalProcessor::knobValue(int k) const { return laneActive[k].load() ? laneValue[k].load() : pKnob[k]->load(); }

cc::EngineParams PedalProcessor::currentParams() const {
    cc::EngineParams e;
    const float sec[8] = { pSec[0]->load(), pSec[1]->load(), pSec[2]->load(), pSec[3]->load(), pSec[4]->load(), pSec[5]->load(), pSec[6]->load(), pSec[7]->load() };
    e.mod[0] = { (int)pFx[0]->load(), knobValue(kCharTilt), knobValue(kCharAmt), sec[0], sec[1], pOn[0]->load() > 0.5f };
    e.mod[1] = { (int)pFx[1]->load(), knobValue(kMovRate), knobValue(kMovAmt), sec[2], sec[3], pOn[1]->load() > 0.5f };
    e.mod[2] = { (int)pFx[2]->load(), knobValue(kDifTime), knobValue(kDifAmt), sec[4], sec[5], pOn[2]->load() > 0.5f };
    e.mod[3] = { (int)pFx[3]->load(), 0.5f, knobValue(kTexAmt), 0.5f, sec[7], pOn[3]->load() > 0.5f };
    e.mix = knobValue(kMix); e.outLevel = sec[6];
    e.bypass = pBypass->load() > 0.5f; e.filterStyle = (int)pFilter->load(); e.capturePost = pCapPost->load() > 0.5f;
    e.order = orderFromIndex((int)pOrder->load());
    e.gate = apvts.getRawParameterValue("gate")->load();
    e.trails = apvts.getRawParameterValue("bypassMode")->load() > 0.5f;
    // калибровка: чем ниже уровень инструмента, тем раньше перегруз (сдвиг SENSITIVITY)
    static const float calibShift[4] = { 0.25f, 0.f, -0.25f, -0.45f };
    e.mod[0].second = cc::clampf(e.mod[0].second + calibShift[(int)pCalib->load()], 0.f, 1.f);
    // BYPASS: все модули сразу, или только выбранные (DUAL BYPASS); двойное нажатие — вся педаль
    bool allDual = true; for (auto* d : pDual) allDual = allDual && d->load() > 0.5f;
    if (pBypassAll->load() > 0.5f) e.bypass = true;
    else if (e.bypass && !allDual) { e.bypass = false; for (int k = 0; k < 4; ++k) if (pDual[k]->load() > 0.5f) e.mod[k].on = false; }
    return e;
}

void PedalProcessor::tapTempo() { tapReq = true; }

void PedalProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    handleMidi(midi, n);
    midi.clear();
    namHost.setEnabled(apvts.getRawParameterValue("namOn")->load() > 0.5f);
    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    for (int c = inCh; c < outCh; ++c) buffer.clear(c, 0, n);
    if (buffer.getNumChannels() < 2) return;
    if (inCh == 1) buffer.copyFrom(1, 0, buffer, 0, 0, n);

    // tap tempo
    if (tapReq.exchange(false)) engine.tap(juce::Time::getMillisecondCounterHiRes() * 0.001);
    if (clearTapReq.exchange(false)) engine.clearTap();
    tapShown = engine.tapPeriod();

    // аудиофайл вместо входа
    if (filePlaying.load()) {
        juce::SpinLock::ScopedTryLockType lock(fileLock);
        if (lock.isLocked() && fileBuf.getNumSamples() > 1) {
            const double step = fileSr / sr; const int len = fileBuf.getNumSamples(), fch = fileBuf.getNumChannels();
            auto* L = buffer.getWritePointer(0); auto* R = buffer.getWritePointer(1);
            for (int i = 0; i < n; ++i) {
                int i0 = (int)filePos; float t = (float)(filePos - i0); int i1 = (i0 + 1) % len;
                float l = fileBuf.getSample(0, i0) * (1 - t) + fileBuf.getSample(0, i1) * t;
                float r = fch > 1 ? fileBuf.getSample(1, i0) * (1 - t) + fileBuf.getSample(1, i1) * t : l;
                L[i] = l; R[i] = r;
                filePos += step; if (filePos >= len) filePos -= len;
            }
        }
    }

    // GESTURE: управление записью и проигрывание петель ручек (100 раз в секунду)
    if (gestureClearReq.exchange(false)) { for (auto& a : laneActive) a = false; gestureRec = false; }
    if (gestureToggleReq.exchange(false)) {
        if (!gestureRec.load()) { gestureRec = true; recLen = 0; recTap = engine.tapPeriod(); for (int k = 0; k < kNumKnobs; ++k) { recStart[k] = pKnob[k]->load(); moved[k] = false; } }
        else {
            gestureRec = false;
            if (recLen > 10) {
                bool any = false;
                for (int k = 0; k < kNumKnobs; ++k) if (moved[k]) { std::copy(recBuf[k].begin(), recBuf[k].begin() + recLen, lane[k].begin()); laneActive[k] = true; any = true; }
                if (any) { laneLen = recLen; lanePos = 0; }
            }
        }
    }
    laneTick += n / sr * kLaneRate;
    while (laneTick >= 1.0) {
        laneTick -= 1.0;
        if (gestureRec.load() && recLen < kLaneMax) {
            for (int k = 0; k < kNumKnobs; ++k) { float v = pKnob[k]->load(); recBuf[k][recLen] = v; if (std::abs(v - recStart[k]) > 0.01f) moved[k] = true; }
            ++recLen;
        }
        // скорость петель меняется темпом Tap относительно темпа при записи
        float speed = (recTap > 0 && engine.tapPeriod() > 0) ? recTap / engine.tapPeriod() : 1.f;
        if (laneLen > 0) { lanePos += speed; while (lanePos >= laneLen) lanePos -= laneLen; }
        // покрутил записанную ручку вне записи — её петля удаляется
        for (int k = 0; k < kNumKnobs; ++k) {
            float v = pKnob[k]->load();
            if (!gestureRec.load() && laneActive[k].load() && std::abs(v - lastKnob[k]) > 0.004f) laneActive[k] = false;
            lastKnob[k] = v;
        }
    }
    for (int k = 0; k < kNumKnobs; ++k) {
        if (gestureRec.load() && moved[k]) laneActive[k] = false;           // перезапись: пока пишем, ручка живая
        if (laneActive[k].load() && laneLen > 0) {
            int i0 = (int)lanePos, i1 = (i0 + 1) % laneLen; float t = (float)(lanePos - i0);
            laneValue[k] = lane[k][i0] * (1 - t) + lane[k][i1] * t;
        }
    }

    if (calibListen.load()) {   // авто-калибровка: пиковый уровень за 3 секунды
        for (int c = 0; c < 2; ++c) calibPeak = juce::jmax(calibPeak, buffer.getMagnitude(c, 0, n));
        calibSamples += n;
        if (calibSamples > sr * 3.0) {
            int lvl = calibPeak < 0.12f ? 0 : calibPeak < 0.3f ? 1 : calibPeak < 0.65f ? 2 : 3;
            if (auto* pp = apvts.getParameter("calib")) pp->setValueNotifyingHost(pp->convertTo0to1((float)lvl));
            calibListen = false;
        }
    }

    auto params = currentParams();
    float* L = buffer.getWritePointer(0); float* R = buffer.getWritePointer(1);
    for (int i = 0; i < n; i += 512) engine.process(L + i, R + i, juce::jmin(512, n - i), params);
}

bool PedalProcessor::loadFile(const juce::File& f) {
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(f));
    if (!reader) return false;
    const int64_t maxLen = (int64_t)(reader->sampleRate * 60 * 15);
    const int len = (int)juce::jmin<int64_t>(reader->lengthInSamples, maxLen);
    juce::AudioBuffer<float> tmp((int)juce::jlimit<unsigned int>(1, 2, reader->numChannels), len);
    reader->read(&tmp, 0, len, 0, true, true);
    {
        const juce::SpinLock::ScopedLockType lock(fileLock);
        fileBuf = std::move(tmp); fileSr = reader->sampleRate; filePos = 0;
    }
    fileName = f.getFileName(); filePath = f; fileLoaded = true;
    return true;
}

bool PedalProcessor::exportFile(const juce::File& out, std::function<void(float)> progress) {
    juce::AudioBuffer<float> src;
    double srcRate;
    { const juce::SpinLock::ScopedLockType lock(fileLock); src.makeCopyOf(fileBuf); srcRate = fileSr; }
    if (src.getNumSamples() < 2) return false;
    const int tail = (int)(srcRate * 4.0), total = src.getNumSamples() + tail;
    juce::AudioBuffer<float> buf(2, total); buf.clear();
    buf.copyFrom(0, 0, src, 0, 0, src.getNumSamples());
    buf.copyFrom(1, 0, src, src.getNumChannels() > 1 ? 1 : 0, 0, src.getNumSamples());
    auto eng = std::make_unique<cc::Engine>();
    eng->prepare((float)srcRate, 512);
    // свой экземпляр слепков, чтобы не мешать живому звуку
    auto namCopy = std::make_unique<ccnam::Host>();
    if (apvts.getRawParameterValue("namOn")->load() > 0.5f && namCount(-1) > 0) {
        namCopy->prepare(srcRate, 512);
        namCopy->setLibrary(ccnam::Library::load(namFolder().getFullPathName().toStdString()));
        eng->neural = namCopy.get();
    }
    const auto params = currentParams();
    float* L = buf.getWritePointer(0); float* R = buf.getWritePointer(1);
    for (int i = 0; i < total; i += 512) {
        eng->process(L + i, R + i, juce::jmin(512, total - i), params);
        if (progress && (i / 512) % 200 == 0) progress((float)i / total);
    }
    out.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
    if (!stream) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), srcRate, 2, 24, {}, 0));
    if (!writer) return false;
    stream.release();
    writer->writeFromAudioSampleBuffer(buf, 0, total);
    if (progress) progress(1.f);
    return true;
}

juce::ValueTree PedalProcessor::gestureState() const {
    juce::ValueTree g("GESTURE");
    g.setProperty("len", laneLen, nullptr); g.setProperty("tap", engine.tapPeriod(), nullptr); g.setProperty("recTap", recTap, nullptr);
    for (int k = 0; k < kNumKnobs; ++k) if (laneActive[k].load() && laneLen > 0) {
        juce::MemoryBlock mb(lane[k].data(), sizeof(float) * (size_t)laneLen);
        g.setProperty(juce::Identifier("k" + juce::String(k)), mb.toBase64Encoding(), nullptr);
    }
    return g;
}
void PedalProcessor::restoreGestureState(const juce::ValueTree& g) {
    for (auto& a : laneActive) a = false;
    if (!g.isValid()) return;
    int len = juce::jlimit(0, kLaneMax, (int)g.getProperty("len", 0));
    recTap = (float)(double)g.getProperty("recTap", 0.0);
    float tp = (float)(double)g.getProperty("tap", 0.0);
    if (tp > 0) { engine.clearTap(); engine.tap(1.0); engine.tap(1.0 + tp); } else engine.clearTap();
    laneLen = len; lanePos = 0;
    for (int k = 0; k < kNumKnobs; ++k) {
        auto s = g.getProperty(juce::Identifier("k" + juce::String(k))).toString();
        if (s.isEmpty() || len == 0) continue;
        juce::MemoryBlock mb; if (!mb.fromBase64Encoding(s) || mb.getSize() < sizeof(float) * (size_t)len) continue;
        std::memcpy(lane[k].data(), mb.getData(), sizeof(float) * (size_t)len);
        lastKnob[k] = pKnob[k]->load();
        laneActive[k] = true;
    }
}

juce::File PedalProcessor::presetFile(int slot) const {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Color Pedal").getChildFile("Presets");
    dir.createDirectory();
    return dir.getChildFile(juce::String::formatted("P%02d.xml", slot));
}
bool PedalProcessor::savePreset(int slot) {
    auto st = apvts.copyState();
    st.removeChild(st.getChildWithName("GESTURE"), nullptr);
    st.appendChild(gestureState(), nullptr);
    if (auto xml = st.createXml()) return xml->writeTo(presetFile(slot));
    return false;
}
bool PedalProcessor::loadPreset(int slot) {
    auto f = presetFile(slot);
    if (auto xml = juce::XmlDocument::parse(f)) {
        if (xml->hasTagName(apvts.state.getType())) {
            auto vt = juce::ValueTree::fromXml(*xml);
            auto g = vt.getChildWithName("GESTURE"); auto gc = g.createCopy(); vt.removeChild(g, nullptr);
            apvts.replaceState(vt); restoreGestureState(gc); currentPreset = slot; return true;
        }
    }
    currentPreset = slot;
    return false;
}

void PedalProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty("preset", currentPreset, nullptr);
    state.removeChild(state.getChildWithName("GESTURE"), nullptr);
    state.appendChild(gestureState(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}
void PedalProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType())) {
            auto vt = juce::ValueTree::fromXml(*xml);
            currentPreset = (int)vt.getProperty("preset", 1);
            auto g = vt.getChildWithName("GESTURE"); auto gc = g.createCopy(); vt.removeChild(g, nullptr);
            apvts.replaceState(vt); restoreGestureState(gc);
        }
}

// ---------------------------------------------------------------------------------------------
// NAM: папка со слепками
static juce::File settingsDir() {
    auto d = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Color Pedal");
    d.createDirectory(); return d;
}
juce::File PedalProcessor::namFolder() const {
    auto cfg = settingsDir().getChildFile("nam_folder.txt");
    if (cfg.existsAsFile()) { juce::File f(cfg.loadFileAsString().trim()); if (f.isDirectory()) return f; }
    auto d = settingsDir().getChildFile("NAM"); d.createDirectory(); return d;
}
void PedalProcessor::setNamFolder(const juce::File& f) {
    settingsDir().getChildFile("nam_folder.txt").replaceWithText(f.getFullPathName());
    reloadNam();
}
void PedalProcessor::reloadNam() {
    if (namBusy.exchange(true)) return;
    auto folder = namFolder().getFullPathName().toStdString();
    loader.addJob([this, folder] {
        auto lib = ccnam::Library::load(folder);
        namHost.setLibrary(lib);
        { std::lock_guard<std::mutex> g(uiLibLock); uiLib = lib; }
        namBusy = false;
    });
}
juce::String PedalProcessor::namReport() const {
    std::lock_guard<std::mutex> g(uiLibLock);
    return uiLib ? juce::String::fromUTF8(uiLib->report.c_str()) : juce::String();
}
int PedalProcessor::namCount(int bank) const {
    std::lock_guard<std::mutex> g(uiLibLock);
    if (!uiLib) return 0;
    if (bank < 0) return uiLib->total();
    return bank < ccnam::NumBanks ? (int)uiLib->banks[bank].size() : 0;
}
juce::String PedalProcessor::namActiveName(int slot) const {
    int b = namHost.activeBank(slot), m = namHost.activeModel(slot);
    std::lock_guard<std::mutex> g(uiLibLock);
    if (!uiLib || b < 0 || b >= ccnam::NumBanks || m < 0 || m >= (int)uiLib->banks[b].size()) return {};
    return juce::String::fromUTF8(uiLib->banks[b][(size_t)m].name.c_str());
}

// ---------------------------------------------------------------------------------------------
// MIDI — по таблице из инструкции к педали (канал любой)
void PedalProcessor::setParam(const char* id, float norm) {
    if (auto* pp = apvts.getParameter(id)) pp->setValueNotifyingHost(juce::jlimit(0.f, 1.f, norm));
}
void PedalProcessor::handleMidi(const juce::MidiBuffer& midi, int n) {
    static const char* modOn[4] = { "charOn", "movOn", "difOn", "texOn" };
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        if (msg.isMidiClock()) {   // 24 тика на четверть — темп для Tap, Gesture и синхронных эффектов
            long long now = sampleClock + meta.samplePosition;
            if (lastClockTick >= 0) {
                double d = (double)(now - lastClockTick);
                if (d > sr) { clockTicks = 0; tickAvg = 0; }
                else { tickAvg = tickAvg > 0 ? tickAvg * 0.92 + d * 0.08 : d; if (++clockTicks >= 24) engine.setTapPeriod((float)(tickAvg * 24.0 / sr)); }
            }
            lastClockTick = now;
            continue;
        }
        if (msg.isMidiStart()) { clockTicks = 0; tickAvg = 0; lastClockTick = -1; continue; }
        if (msg.isProgramChange()) {
            int pc = msg.getProgramChangeNumber();
            if (pc < kNumPresets) { pendingProgram = pc + 1; triggerAsyncUpdate(); }
            lastMidiCode = -pc - 1;
            continue;
        }
        if (!msg.isController()) continue;
        const int cc = msg.getControllerNumber(), v = msg.getControllerValue();
        const float nv = v / 127.f;
        lastMidiCode = cc * 1000 + v;
        if (cc >= 64 && cc <= 71) setParam(knobIds[cc - 64], nv);                       // основные ручки
        else if (cc >= 72 && cc <= 79) setParam(secIds[cc - 72], nv);                   // вторые функции
        else if (cc >= 16 && cc <= 19) {                                                 // выбор эффекта / OFF
            int m = cc - 16;
            if (v >= 110) setParam(modOn[m], 0.f);
            else { if (auto* pp = apvts.getParameter(fxIds[m])) pp->setValueNotifyingHost(pp->convertTo0to1((float)juce::jmin(4, v / 22))); setParam(modOn[m], 1.f); }
        }
        else if (cc >= 103 && cc <= 106) setParam(modOn[cc - 103], v >= 64 ? 1.f : 0.f); // модуль вкл/выкл
        else if (cc == 91) { setParam("bypassAll", 0.f); setParam("bypass", v >= 64 ? 0.f : 1.f); }
        else if (cc == 92) {
            if (v < 32) { setParam("bypassAll", 1.f); setParam("bypass", 1.f); }           // полный байпас
            else if (v < 64) { setParam("bypassAll", 0.f); setParam("bypass", 1.f); }      // DUAL BYPASS
            else { setParam("bypassAll", 0.f); setParam("bypass", 0.f); }
        }
        else if (cc == 80) gestureToggle();
        else if (cc == 81) gestureClearAll();
        else if (cc == 82) { if (v < 44) captureClear(); else if (v < 88) captureStop(); else captureStart(); }
        else if (cc == 83) setParam("capturePost", v < 64 ? 1.f : 0.f);
        else if (cc == 84) { int st = v < 43 ? 1 : v < 86 ? 0 : 2; setParam("filterStyle", st / 2.f); }   // LPF / TILT / HPF
        else if (cc == 93) { if (v > 0) engine.tap(juce::Time::getMillisecondCounterHiRes() * 0.001); }
        else if (cc == 94) { if (auto* pp = apvts.getParameter("calib")) pp->setValueNotifyingHost(pp->convertTo0to1((float)juce::jmin(3, v / 32))); }
        else if (cc == 95) { if (v > 0) startAutoCalibration(); }
    }
    sampleClock += n;
}
void PedalProcessor::handleAsyncUpdate() {
    int pr = pendingProgram.exchange(0);
    if (pr > 0) loadPreset(pr);
}

juce::AudioProcessorEditor* PedalProcessor::createEditor() { return new PedalEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PedalProcessor(); }
