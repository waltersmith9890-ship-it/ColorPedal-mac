#include "PluginEditor.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace {
juce::String ru(const char* s) { return juce::String::fromUTF8(s); }
juce::Font font(float h, bool bold = false) { return juce::Font(juce::FontOptions(h, bold ? juce::Font::bold : juce::Font::plain)); }

const juce::Colour cBody(0xffe8e3d9), cEdge(0xffcfc8ba), cLine(0xffbfb7a9), cInk(0xff2a2926), cSub(0xff6d685f), cStrip(0xff1c1b19), cTeal(0xff2ec4b6);
const juce::Colour capCol[kNumKnobs] = { juce::Colour(0xffe8452c), juce::Colour(0xffe8452c), juce::Colour(0xfff0c21b), juce::Colour(0xfff0c21b),
                                         juce::Colour(0xff3db54a), juce::Colour(0xff3db54a), juce::Colour(0xffeeece6), juce::Colour(0xff56c6e6) };
const juce::Colour fxCol[5] = { juce::Colour(0xffe0413a), juce::Colour(0xfff2b21b), juce::Colour(0xff36b04a), juce::Colour(0xff3fb8e0), juce::Colour(0xff8a55d4) };
const char* modName[4] = { "CHARACTER", "MOVEMENT", "DIFFUSION", "TEXTURE" };
const char* fxName[4][5] = { { "DRIVE", "SWEETEN", "FUZZ", "HOWL", "SWELL" }, { "DOUBLER", "VIBRATO", "PHASER", "TREMOLO", "PITCH" },
                             { "CASCADE", "REELS", "SPACE", "COLLAGE", "REVERSE" }, { "FILTER", "SQUASH", "CASSETTE", "BROKEN", "INTERFERENCE" } };
const char* fxIdOf[4] = { "charFx", "movFx", "difFx", "texFx" };
const char* onIdOf[4] = { "charOn", "movOn", "difOn", "texOn" };
const char* secIdOf[kNumKnobs] = { "charSens", "charVol", "movDrift", "movVol", "difDrift", "difVol", "outLevel", "texVol" };
const char* mainLbl[kNumKnobs] = { "TILT", "AMOUNT", "RATE", "AMOUNT", "TIME", "AMOUNT", "MIX", "AMOUNT" };
const char* subLbl[kNumKnobs] = { "SENSITIVITY", "EFFECT VOL", "DRIFT", "EFFECT VOL", "DRIFT", "EFFECT VOL", "OUTPUT LEVEL", "EFFECT VOL" };

constexpr float W = 620, H = 860, X0 = 26, Y0 = 60;
float colX(int i) { return X0 + 28 + i * 132.f; }
constexpr float colW = 122;
} // namespace

// ---------------------------------------------------------------------------------------------
void PedalLook::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) {
    auto& k = static_cast<PedalKnob&>(s);
    auto b = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(2);
    auto c = b.getCentre(); float R = juce::jmin(b.getWidth(), b.getHeight()) / 2.f;
    // шкала
    g.setColour(juce::Colour(0xff4a4741));
    for (int i = 0; i <= 20; ++i) {
        float a = start + (end - start) * i / 20.f, r0 = R * 0.84f, r1 = R * (i % 5 == 0 ? 0.98f : 0.93f);
        g.drawLine(c.x + r0 * std::sin(a), c.y - r0 * std::cos(a), c.x + r1 * std::sin(a), c.y - r1 * std::cos(a), i % 5 == 0 ? 1.4f : 0.9f);
    }
    float rc = R * 0.68f;
    // тень
    g.setColour(juce::Colours::black.withAlpha(0.22f)); g.fillEllipse(c.x - rc + 3, c.y - rc + 5, rc * 2, rc * 2);
    // юбка (тёмная)
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3935), c.x, c.y - rc, juce::Colour(0xff121110), c.x, c.y + rc, false));
    g.fillEllipse(c.x - rc, c.y - rc, rc * 2, rc * 2);
    // колпачок
    float rcap = rc * 0.86f; auto col = k.cap;
    g.setGradientFill(juce::ColourGradient(col.brighter(0.35f), c.x - rcap * 0.4f, c.y - rcap * 0.6f, col.darker(0.35f), c.x + rcap * 0.5f, c.y + rcap * 0.8f, true));
    g.fillEllipse(c.x - rcap, c.y - rcap, rcap * 2, rcap * 2);
    g.setColour(juce::Colours::white.withAlpha(0.18f)); g.drawEllipse(c.x - rcap + 1, c.y - rcap + 1, rcap * 2 - 2, rcap * 2 - 2, 1.2f);
    // текстура колпачка (мелкие точки)
    g.setColour(col.darker(0.25f).withAlpha(0.35f));
    for (int i = -4; i <= 4; ++i) for (int j = -4; j <= 4; ++j) { float px = c.x + i * rcap * 0.2f, py = c.y + j * rcap * 0.2f; if ((px - c.x) * (px - c.x) + (py - c.y) * (py - c.y) < rcap * rcap * 0.8f) g.fillEllipse(px - 0.8f, py - 0.8f, 1.6f, 1.6f); }
    // риска
    float a = start + (end - start) * pos;
    g.setColour(juce::Colour(0xfff6f4ef));
    juce::Path p; p.addRoundedRectangle(-1.6f, -R * 0.98f, 3.2f, R * 0.42f, 1.5f);
    g.fillPath(p, juce::AffineTransform::rotation(a).translated(c.x, c.y));
    // GESTURE: где сейчас записанная ручка
    if (k.showGesture) {
        float ga = start + (end - start) * k.gestureValue, rg = R * 0.9f;
        g.setColour(juce::Colours::white); g.fillEllipse(c.x + rg * std::sin(ga) - 3.5f, c.y - rg * std::cos(ga) - 3.5f, 7, 7);
        g.setColour(juce::Colour(0xffff4a3a)); g.fillEllipse(c.x + rg * std::sin(ga) - 2, c.y - rg * std::cos(ga) - 2, 4, 4);
    }
}

// ---------------------------------------------------------------------------------------------
// окно FX SETUP: порядок модулей, стиль фильтра, где пишет Capture, сброс темпа
class FxSetup : public juce::Component, private juce::Timer {
public:
    explicit FxSetup(PedalProcessor& p) : proc(p) {
        auto order = PedalProcessor::orderFromIndex((int)proc.apvts.getRawParameterValue("order")->load());
        for (int i = 0; i < 4; ++i) {
            for (int m = 0; m < 4; ++m) slot[i].addItem(modName[m], m + 1);
            slot[i].setSelectedId(order[(size_t)i] + 1, juce::dontSendNotification);
            slot[i].onChange = [this, i] { fixOrder(i); };
            addAndMakeVisible(slot[i]);
        }
        filter.addItem("TILT", 1); filter.addItem("LOWPASS", 2); filter.addItem("HIGHPASS", 3);
        filter.setSelectedId((int)proc.apvts.getRawParameterValue("filterStyle")->load() + 1, juce::dontSendNotification);
        filter.onChange = [this] { set("filterStyle", (float)(filter.getSelectedId() - 1) / 2.f); };
        addAndMakeVisible(filter);
        capture.addItem(ru("После эффектов (POST)"), 1); capture.addItem(ru("До эффектов (PRE)"), 2);
        capture.setSelectedId(proc.apvts.getRawParameterValue("capturePost")->load() > 0.5f ? 1 : 2, juce::dontSendNotification);
        capture.onChange = [this] { set("capturePost", capture.getSelectedId() == 1 ? 1.f : 0.f); };
        addAndMakeVisible(capture);
        calib.addItem(ru("Вход: Low — тихие гитары, синты"), 1); calib.addItem(ru("Вход: Medium — хамбакеры, эл. пиано"), 2);
        calib.addItem(ru("Вход: High — горячие датчики, линия"), 3); calib.addItem(ru("Вход: Very High — модуляр, громкая линия"), 4);
        calib.setSelectedId((int)proc.apvts.getRawParameterValue("calib")->load() + 1, juce::dontSendNotification);
        calib.onChange = [this] { set("calib", (float)(calib.getSelectedId() - 1) / 3.f); };
        addAndMakeVisible(calib);
        autoCal.setButtonText(ru("Авто: сыграй аккорд 3 сек")); autoCal.onClick = [this] { proc.startAutoCalibration(); autoCal.setButtonText(ru("Слушаю…")); startTimer(200); };
        addAndMakeVisible(autoCal);
        const char* dual[4] = { "dualChar", "dualMov", "dualDif", "dualTex" };
        for (int k = 0; k < 4; ++k) {
            dualBox[k].setButtonText(modName[k]); dualBox[k].setToggleState(proc.apvts.getRawParameterValue(dual[k])->load() > 0.5f, juce::dontSendNotification);
            dualBox[k].setColour(juce::ToggleButton::textColourId, juce::Colours::white);
            juce::String id = dual[k];
            dualBox[k].onClick = [this, k, id] { set(id.toRawUTF8(), dualBox[k].getToggleState() ? 1.f : 0.f); };
            addAndMakeVisible(dualBox[k]);
        }
        gate.setSliderStyle(juce::Slider::LinearHorizontal); gate.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        gate.setRange(0.0, 1.0); gate.setValue(proc.apvts.getRawParameterValue("gate")->load(), juce::dontSendNotification);
        gate.onValueChange = [this] { set("gate", (float)gate.getValue()); };
        addAndMakeVisible(gate);
        byMode.addItem(ru("Обычный: эффекты замолкают сразу"), 1); byMode.addItem(ru("С хвостами: эхо и реверб дозвучивают"), 2);
        byMode.setSelectedId((int)proc.apvts.getRawParameterValue("bypassMode")->load() + 1, juce::dontSendNotification);
        byMode.onChange = [this] { set("bypassMode", byMode.getSelectedId() == 2 ? 1.f : 0.f); };
        addAndMakeVisible(byMode);
        clearTap.setButtonText(ru("Сбросить темп Tap")); clearTap.onClick = [this] { proc.clearTap(); };
        addAndMakeVisible(clearTap);
        resetSec.setButtonText(ru("Сбросить вторые функции ручек"));
        resetSec.onClick = [this] { for (auto* id : secIdOf) set(id, (juce::String(id) == "movDrift" || juce::String(id) == "difDrift") ? 0.f : 0.5f); };
        addAndMakeVisible(resetSec);
        setSize(330, 560);
    }
    void timerCallback() override { if (!proc.isCalibrating()) { stopTimer(); autoCal.setButtonText(ru("Авто: сыграй аккорд 3 сек")); calib.setSelectedId((int)proc.apvts.getRawParameterValue("calib")->load() + 1, juce::dontSendNotification); } }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff26241f)); g.setColour(juce::Colours::white); g.setFont(font(15, true));
        g.drawText("FX SETUP", 14, 8, 300, 20, juce::Justification::left);
        g.setFont(font(12)); g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawText(ru("Порядок модулей (слева направо по цепочке):"), 14, 30, 300, 16, juce::Justification::left);
        g.drawText(ru("Фильтр в TEXTURE:"), 14, 128, 300, 16, juce::Justification::left);
        g.drawText(ru("Capture записывает:"), 14, 178, 300, 16, juce::Justification::left);
        g.drawText(ru("Калибровка под уровень инструмента:"), 14, 296, 300, 16, juce::Justification::left);
        g.drawText(ru("DUAL BYPASS — что выключает BYPASS:"), 14, 374, 300, 16, juce::Justification::left);
        g.drawText(ru("Шумодав (влево — выкл, вправо — сильнее):"), 14, 446, 300, 16, juce::Justification::left);
        g.drawText(ru("Режим BYPASS:"), 14, 500, 300, 16, juce::Justification::left);
    }
    void resized() override {
        for (int i = 0; i < 4; ++i) slot[i].setBounds(14 + (i % 2) * 154, 50 + (i / 2) * 34, 148, 26);
        filter.setBounds(14, 146, 300, 26); capture.setBounds(14, 196, 300, 26);
        clearTap.setBounds(14, 232, 300, 26); resetSec.setBounds(14, 264, 300, 26);
        calib.setBounds(14, 314, 300, 24); autoCal.setBounds(14, 342, 300, 24);
        for (int k = 0; k < 4; ++k) dualBox[k].setBounds(14 + (k % 2) * 154, 394 + (k / 2) * 24, 150, 22);
        gate.setBounds(14, 466, 300, 24);
        byMode.setBounds(14, 518, 300, 26);
    }
private:
    void set(const char* id, float norm) { if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(norm); }
    void fixOrder(int changed) {
        // выбранный модуль меняется местами с тем, где он стоял
        std::array<int, 4> o; for (int i = 0; i < 4; ++i) o[(size_t)i] = slot[i].getSelectedId() - 1;
        for (int i = 0; i < 4; ++i) if (i != changed && o[(size_t)i] == o[(size_t)changed]) {
            std::array<int, 4> used {}; for (int k = 0; k < 4; ++k) if (k != i) used[(size_t)o[(size_t)k]] = 1;
            for (int m = 0; m < 4; ++m) if (!used[(size_t)m]) { o[(size_t)i] = m; slot[i].setSelectedId(m + 1, juce::dontSendNotification); }
        }
        if (auto* p = proc.apvts.getParameter("order")) p->setValueNotifyingHost(p->convertTo0to1((float)PedalProcessor::indexFromOrder(o)));
    }
    PedalProcessor& proc;
    juce::ComboBox slot[4], filter, capture, calib, byMode;
    juce::TextButton clearTap, resetSec, autoCal;
    juce::ToggleButton dualBox[4];
    juce::Slider gate;
};

// ---------------------------------------------------------------------------------------------
PedalEditor::PedalEditor(PedalProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    setLookAndFeel(&look);
    for (int k = 0; k < kNumKnobs; ++k) {
        for (auto* kn : { &primary[k], &secondary[k] }) { kn->cap = capCol[k]; kn->setLookAndFeel(&look); addAndMakeVisible(*kn); }
        secondary[k].cap = cTeal;
        primAtt[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, PedalProcessor::knobIds[k], primary[k]);
        secAtt[k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, secIdOf[k], secondary[k]);
        secondary[k].setVisible(false);
        primary[k].setDoubleClickReturnValue(true, k == kMix ? 1.0 : 0.5);
        secondary[k].setDoubleClickReturnValue(true, (k == kMovRate || k == kDifTime) ? 0.0 : 0.5);
    }
    openBtn.setButtonText(ru("Открыть аудиофайл")); playBtn.setButtonText(ru("▶ Играть")); exportBtn.setButtonText(ru("Экспорт WAV"));
    namBtn.setButtonText("NAM");
    namBtn.setTooltip(ru("Слепки настоящей педали (Neural Amp Modeler)"));
    namBtn.onClick = [this] { showNamMenu(); };
    for (auto* b : { &openBtn, &playBtn, &exportBtn, &namBtn }) addAndMakeVisible(*b);
    openBtn.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser>(ru("Аудиофайл"), juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.flac;*.caf");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
            auto f = fc.getResult();
            if (f.existsAsFile()) { if (proc.loadFile(f)) { proc.setFilePlaying(true); flash(ru("Файл открыт")); } else flash(ru("Не получилось открыть файл")); }
        });
    };
    playBtn.onClick = [this] { proc.setFilePlaying(!proc.isFilePlaying()); };
    exportBtn.onClick = [this] {
        if (!proc.hasFile()) { flash(ru("Сначала открой аудиофайл")); return; }
        auto def = proc.getFilePath().getSiblingFile(proc.getFilePath().getFileNameWithoutExtension() + " pedal.wav");
        chooser = std::make_unique<juce::FileChooser>(ru("Сохранить как"), def, "*.wav");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& fc) {
            auto f = fc.getResult(); if (f == juce::File()) return;
            f = f.withFileExtension("wav");
            exportProgress = 0.f;
            juce::Component::SafePointer<PedalEditor> safe(this);
            juce::Thread::launch([this, safe, f] {
                bool ok = proc.exportFile(f, [safe, this](float pr) { juce::MessageManager::callAsync([safe, pr] { if (safe) safe->exportProgress = pr; }); });
                juce::MessageManager::callAsync([safe, ok] { if (safe) { safe->exportProgress = -1.f; safe->flash(ok ? ru("Готово: WAV сохранён") : ru("Ошибка экспорта")); } });
            });
        });
    };
    setSize((int)W, (int)H);
    startTimerHz(30);
}

PedalEditor::~PedalEditor() {
    stopTimer();
    for (int k = 0; k < kNumKnobs; ++k) { primary[k].setLookAndFeel(nullptr); secondary[k].setLookAndFeel(nullptr); }
    setLookAndFeel(nullptr);
}

void PedalEditor::resized() {
    openBtn.setBounds(14, 14, 150, 28); playBtn.setBounds(170, 14, 96, 28); exportBtn.setBounds(W - 14 - 110, 14, 110, 28); namBtn.setBounds(W - 14 - 110 - 6 - 56, 14, 56, 28);
    body = { X0, Y0, W - 2 * X0, H - Y0 - 22 };
    const float topY = Y0 + 92, amtY = Y0 + 222, ks = 84;
    for (int i = 0; i < 4; ++i) {
        float cx = colX(i) + colW / 2;
        knobCentre[i * 2] = { cx, topY }; knobCentre[i * 2 + 1] = { cx, amtY };
    }
    // у четвёртой колонки сверху MIX, снизу AMOUNT текстуры
    knobCentre[kMix] = { colX(3) + colW / 2, topY }; knobCentre[kTexAmt] = { colX(3) + colW / 2, amtY };
    for (int k = 0; k < kNumKnobs; ++k) {
        auto r = juce::Rectangle<float>(ks, ks).withCentre(knobCentre[k]).toNearestInt();
        primary[k].setBounds(r); secondary[k].setBounds(r);
    }
    for (int i = 0; i < 4; ++i) {
        float cx = colX(i) + colW / 2;
        ledBtn[i] = juce::Rectangle<float>(28, 28).withCentre({ cx, Y0 + 318 });
        for (int f = 0; f < 5; ++f) listRow[i][f] = { colX(i) + 8, Y0 + 368 + f * 22.f, colW - 16, 20 };
    }
    for (int r = 0; r < 4; ++r) menuRow[r] = { X0 + 370, Y0 + 500 + r * 16.f, 180, 15 };
    tapSw = juce::Rectangle<float>(58, 58).withCentre({ X0 + 92, Y0 + 660 });
    bypassSw = juce::Rectangle<float>(58, 58).withCentre({ W - X0 - 92, Y0 + 660 });
    bars = { W / 2 - 62, Y0 + 636, 124, 40 };
    arrowL = juce::Rectangle<float>(22, 22).withCentre({ X0 + 34, Y0 + 660 });
    arrowR = juce::Rectangle<float>(22, 22).withCentre({ W - X0 - 34, Y0 + 660 });
}

int PedalEditor::fxOf(int m) const { return (int)proc.apvts.getRawParameterValue(fxIdOf[m])->load(); }
bool PedalEditor::moduleOn(int m) const { return proc.apvts.getRawParameterValue(onIdOf[m])->load() > 0.5f; }
void PedalEditor::setChoice(const char* id, int v) { if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1((float)v)); }
void PedalEditor::setBool(const char* id, bool v) { if (auto* p = proc.apvts.getParameter(id)) p->setValueNotifyingHost(v ? 1.f : 0.f); }
void PedalEditor::flash(const juce::String& m) { flashText = m; flashTicks = 75; repaint(); }

void PedalEditor::setSecondary(bool on) {
    secondaryMode = on;
    for (int k = 0; k < kNumKnobs; ++k) { primary[k].setVisible(!on); secondary[k].setVisible(on); }
    repaint();
}

void PedalEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff2b2a27));
    // верхняя полоска: файл
    g.setColour(juce::Colours::white.withAlpha(0.8f)); g.setFont(font(13));
    juce::String fl = proc.hasFile() ? proc.getFileName() : ru("Звук идёт со входа (гитара, микрофон) или открой аудиофайл");
    if (!proc.hasFile() && inputMuted) fl = builtInMic ? ru("Вход — встроенный микрофон: выбери гитарный интерфейс в Options → Audio Settings") : ru("Вход выключен: Options → Audio Settings");
    if (exportProgress >= 0) fl = ru("Экспорт… ") + juce::String((int)(exportProgress * 100)) + "%";
    g.drawText(fl, 274, 14, (int)W - 274 - 200, 28, juce::Justification::centredLeft, true);

    // корпус педали
    g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(body.translated(0, 8).expanded(2), 16);
    g.setGradientFill(juce::ColourGradient(cBody.brighter(0.04f), body.getX(), body.getY(), cBody.darker(0.06f), body.getRight(), body.getBottom(), false));
    g.fillRoundedRectangle(body, 14);
    g.setColour(cEdge); g.drawRoundedRectangle(body.reduced(1), 14, 2);

    const bool sec = secondaryMode;
    // рамки модулей
    g.setColour(cLine);
    for (int i = 0; i < 3; ++i) g.drawRoundedRectangle(colX(i), Y0 + 22, colW, 282, 10, 1.3f);
    g.drawRoundedRectangle(colX(3), Y0 + 160, colW, 144, 10, 1.3f);
    for (int i = 0; i < 4; ++i) g.drawRoundedRectangle(colX(i), Y0 + 332, colW, 148, 10, 1.3f);

    // подписи ручек
    for (int k = 0; k < kNumKnobs; ++k) {
        auto c = knobCentre[k];
        g.setColour(sec ? cSub.withAlpha(0.7f) : cInk); g.setFont(font(14, true));
        g.drawText(mainLbl[k], (int)(c.x - 60), (int)(c.y + 40), 120, 16, juce::Justification::centred);
        g.setColour(sec ? cInk : cSub); g.setFont(font(10.5f, sec));
        g.drawText(subLbl[k], (int)(c.x - 60), (int)(c.y + 56), 120, 13, juce::Justification::centred);
    }
    // подписи у TILT: DARK / BRIGHT
    g.setFont(font(9)); g.setColour(cSub);
    g.drawText("DARK", (int)knobCentre[0].x - 52, (int)knobCentre[0].y - 34, 30, 10, juce::Justification::left);
    g.drawText("BRIGHT", (int)knobCentre[0].x + 18, (int)knobCentre[0].y - 34, 40, 10, juce::Justification::right);

    // кнопки модулей со светодиодом
    for (int i = 0; i < 4; ++i) {
        auto r = ledBtn[i]; bool on = moduleOn(i);
        juce::Colour c = sec ? cTeal : fxCol[fxOf(i)];
        if (proc.isGestureRecording()) c = juce::Colour(0xffff4a3a);
        else if (proc.anyGesture() && !sec) c = c.interpolatedWith(juce::Colours::white, 0.5f + 0.5f * std::sin(phase * 3.f));
        g.setColour(juce::Colours::black.withAlpha(0.25f)); g.fillEllipse(r.translated(1, 3));
        g.setColour(juce::Colour(0xffd9d4ca)); g.fillEllipse(r);
        auto in = r.reduced(5);
        if (on) {
            g.setGradientFill(juce::ColourGradient(c.withAlpha(0.55f), in.getCentreX(), in.getCentreY(), c.withAlpha(0.f), in.getCentreX(), in.getY() - 14, true));
            g.fillEllipse(in.expanded(12));
            g.setGradientFill(juce::ColourGradient(c.brighter(0.6f), in.getCentreX(), in.getCentreY() - 2, c, in.getRight(), in.getBottom(), true));
        } else g.setColour(juce::Colour(0xff8f8a82));
        g.fillEllipse(in);
    }
    // списки эффектов
    for (int i = 0; i < 4; ++i) {
        g.setColour(cInk); g.setFont(font(14, true));
        g.drawText(modName[i], (int)colX(i), (int)(Y0 + 340), (int)colW, 20, juce::Justification::centred);
        int cur = fxOf(i);
        for (int f = 0; f < 5; ++f) {
            auto r = listRow[i][f];
            if (f == cur) { g.setColour(juce::Colour(0x1a000000)); g.fillRoundedRectangle(r, 4); }
            g.setColour(fxCol[f]); g.fillRect(r.getX() + 4, r.getCentreY() - 5, 10.f, 10.f);
            g.setColour(f == cur ? cInk : cSub); g.setFont(font(11.5f, f == cur));
            g.drawText(fxName[i][f], (int)r.getX() + 22, (int)r.getY(), (int)r.getWidth() - 22, (int)r.getHeight(), juce::Justification::centredLeft);
            // метка «NAM»: для этого эффекта есть слепки настоящей педали (горит, когда звучит слепок)
            int bank = ccnam::Host::bankFor(i, f);
            if (bank >= 0 && proc.namCount(bank) > 0) {
                bool live = proc.namActiveBank(i == 0 ? 0 : 1) == bank && moduleOn(i);
                auto tag = juce::Rectangle<float>(r.getRight() - 30, r.getCentreY() - 6, 27, 12);
                g.setColour(live ? juce::Colour(0xff2f9e5b) : juce::Colour(0x33000000)); g.fillRoundedRectangle(tag, 3);
                g.setColour(live ? juce::Colours::white : cSub); g.setFont(font(8.5f, true));
                g.drawText("NAM", tag, juce::Justification::centred);
            }
        }
    }
    // чёрная полоса (место логотипа оставлено пустым)
    auto strip = juce::Rectangle<float>(colX(0), Y0 + 492, colX(3) + colW - colX(0), 72);
    g.setColour(cStrip); g.fillRoundedRectangle(strip, 5);
    const char* menu[4] = { "SECONDARY", "GESTURE", "FX SETUP", "COPY/SAVE" };
    for (int r = 0; r < 4; ++r) {
        bool lit = (r == 0 && sec) || (r == 1 && (proc.isGestureRecording() || proc.anyGesture()));
        g.setColour(lit ? juce::Colours::white : juce::Colour(0xffd8d4cc)); g.setFont(font(10.5f, true));
        g.drawText(menu[r], (int)menuRow[r].getX(), (int)menuRow[r].getY(), 100, 15, juce::Justification::right);
        static const int pattern[4][4] = { { 1, 1, 0, 0 }, { 0, 0, 1, 1 }, { 1, 0, 0, 1 }, { 0, 1, 1, 0 } };
        for (int d = 0; d < 4; ++d) {
            float dx = menuRow[r].getX() + 110 + d * 11.f, dy = menuRow[r].getCentreY();
            g.setColour(juce::Colour(0xffd8d4cc));
            if (pattern[r][d]) g.fillEllipse(dx - 3, dy - 3, 6, 6); else g.drawEllipse(dx - 3, dy - 3, 6, 6, 1);
        }
    }
    if (flashTicks > 0) { g.setColour(juce::Colours::white.withAlpha(juce::jmin(1.f, flashTicks / 20.f))); g.setFont(font(14, true)); g.drawText(flashText, (int)strip.getX() + 14, (int)strip.getY(), 330, (int)strip.getHeight(), juce::Justification::centredLeft); }

    // футсвичи
    auto drawSwitch = [&](juce::Rectangle<float> r) {
        g.setColour(juce::Colours::black.withAlpha(0.3f)); g.fillEllipse(r.translated(2, 4));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff5a5a5c), r.getX(), r.getY(), juce::Colour(0xff1d1d1f), r.getRight(), r.getBottom(), false)); g.fillEllipse(r);
        auto m = r.reduced(8);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff2f2f2), m.getX(), m.getY(), juce::Colour(0xff8a8a8c), m.getRight(), m.getBottom(), false)); g.fillEllipse(m);
        auto t = m.reduced(8); g.setGradientFill(juce::ColourGradient(juce::Colour(0xffffffff), t.getX(), t.getY(), juce::Colour(0xffa8a8aa), t.getRight(), t.getBottom(), false)); g.fillEllipse(t);
    };
    drawSwitch(tapSw); drawSwitch(bypassSw);
    // подписи у футсвичей
    int capState = proc.captureState();
    float tp = proc.getTapPeriod();
    bool tapBlink = tp > 0 && std::fmod(juce::Time::getMillisecondCounterHiRes() * 0.001, (double)tp) < 0.08;
    g.setFont(font(13, true));
    g.setColour(tapBlink ? juce::Colour(0xffe8452c) : cInk); g.drawEllipse(tapSw.getRight() + 8, tapSw.getCentreY() - 15, 8, 8, 1.4f);
    g.setColour(cInk); g.drawText("TAP", (int)tapSw.getRight() + 20, (int)tapSw.getCentreY() - 20, 80, 16, juce::Justification::left);
    juce::Colour capC = capState == 1 ? juce::Colour(0xffe8452c) : capState == 2 ? (proc.captureIsSustain() ? juce::Colour(0xff3fb8e0) : juce::Colour(0xff36b04a)) : cInk;
    g.setColour(capC); g.drawEllipse(tapSw.getRight() + 8, tapSw.getCentreY() + 3, 8, 8, 1.4f);
    if (capState) g.fillEllipse(tapSw.getRight() + 8, tapSw.getCentreY() + 3, 8, 8);
    g.setColour(cInk); g.drawText("CAPTURE", (int)tapSw.getRight() + 20, (int)tapSw.getCentreY() - 2, 90, 16, juce::Justification::left);
    bool byp = proc.apvts.getRawParameterValue("bypass")->load() > 0.5f || proc.apvts.getRawParameterValue("bypassAll")->load() > 0.5f;
    g.setColour(juce::Colour(0xffc7302a)); g.drawText("BYPASS", (int)bypassSw.getX() - 112, (int)bypassSw.getCentreY() - 20, 86, 16, juce::Justification::right);
    g.drawEllipse(bypassSw.getX() - 20, bypassSw.getCentreY() - 15, 8, 8, 1.4f);
    if (!byp) g.fillEllipse(bypassSw.getX() - 20, bypassSw.getCentreY() - 15, 8, 8);
    g.drawText("PRESETS", (int)bypassSw.getX() - 112, (int)bypassSw.getCentreY() - 2, 86, 16, juce::Justification::right);
    g.fillEllipse(bypassSw.getX() - 20, bypassSw.getCentreY() + 3, 8, 8);
    // стрелки пресетов
    juce::Path al; al.addTriangle(arrowL.getCentreX() - 6, arrowL.getCentreY() - 4, arrowL.getCentreX() + 6, arrowL.getCentreY() - 4, arrowL.getCentreX(), arrowL.getCentreY() + 5);
    juce::Path ar; ar.addTriangle(arrowR.getCentreX() - 6, arrowR.getCentreY() + 4, arrowR.getCentreX() + 6, arrowR.getCentreY() + 4, arrowR.getCentreX(), arrowR.getCentreY() - 5);
    g.setColour(juce::Colour(0xffc7302a)); g.fillPath(al); g.fillPath(ar);

    // четыре светящиеся полоски: порядок модулей и их цвет
    auto order = PedalProcessor::orderFromIndex((int)proc.apvts.getRawParameterValue("order")->load());
    for (int k = 0; k < 4; ++k) {
        int m = order[(size_t)k];
        auto r = juce::Rectangle<float>(bars.getX() + k * 31.f, bars.getY(), 26, bars.getHeight());
        juce::Colour c = fxCol[fxOf(m)];
        if (sec) c = cTeal;
        if (capState == 1) c = juce::Colour(0xffe8452c);
        const char* dualId[4] = { "dualChar", "dualMov", "dualDif", "dualTex" };
        bool offBySwitch = proc.apvts.getRawParameterValue("bypassAll")->load() > 0.5f
            || (proc.apvts.getRawParameterValue("bypass")->load() > 0.5f && proc.apvts.getRawParameterValue(dualId[m])->load() > 0.5f);
        if (offBySwitch || !moduleOn(m)) c = juce::Colour(0xffb9b4ab);
        g.setColour(c.withAlpha(0.35f)); g.fillRoundedRectangle(r.expanded(3), 5);
        g.setGradientFill(juce::ColourGradient(c.brighter(0.5f), r.getCentreX(), r.getY(), c, r.getCentreX(), r.getBottom(), false));
        g.fillRoundedRectangle(r, 3);
    }
    g.setColour(cSub); g.setFont(font(12, true));
    g.drawText(juce::String::formatted("P%02d", proc.currentPreset), (int)bars.getX(), (int)bars.getBottom() + 6, (int)bars.getWidth(), 16, juce::Justification::centred);
}

void PedalEditor::mouseDown(const juce::MouseEvent& e) {
    auto p = e.position;
    for (int i = 0; i < 4; ++i) if (ledBtn[i].expanded(4).contains(p)) { ledDown = i; ledDownTime[i] = juce::Time::getMillisecondCounterHiRes(); return; }
    if (tapSw.contains(p)) { tapDownTime = juce::Time::getMillisecondCounterHiRes(); tapHolding = true; return; }
    if (bypassSw.contains(p)) { bypassDownTime = juce::Time::getMillisecondCounterHiRes(); return; }
}

void PedalEditor::mouseUp(const juce::MouseEvent& e) {
    auto p = e.position; const double now = juce::Time::getMillisecondCounterHiRes();
    if (ledDown >= 0) {
        int i = ledDown; ledDown = -1;
        if (ledBtn[i].expanded(4).contains(p)) {
            if (e.mods.isPopupMenu() || now - ledDownTime[i] > 450) setBool(onIdOf[i], !moduleOn(i));       // долгое нажатие — выкл/вкл модуля
            else { if (!moduleOn(i)) setBool(onIdOf[i], true); else setChoice(fxIdOf[i], (fxOf(i) + 1) % 5); }
        }
        repaint(); return;
    }
    if (tapHolding) {
        tapHolding = false;
        if (captureRecording) { proc.captureStop(); captureRecording = false; flash(ru("Capture: петля играет")); }
        else if (proc.captureState() == 2) { proc.captureClear(); flash(ru("Capture очищен")); }
        else if (e.mods.isPopupMenu()) { proc.clearTap(); flash(ru("Темп сброшен")); }
        else proc.tapTempo();
        repaint(); return;
    }
    if (bypassSw.contains(p)) {
        if (e.mods.isPopupMenu() || now - bypassDownTime > 600) showPresetMenu();
        else if (secondaryMode) setSecondary(false);                                 // BYPASS выходит из меню
        else if (proc.isGestureRecording()) { proc.gestureToggle(); flash(ru("Gesture: играет запись")); }
        else if (e.getNumberOfClicks() >= 2) {                                        // двойное — вся педаль
            bool all = proc.apvts.getRawParameterValue("bypassAll")->load() > 0.5f;
            setBool("bypass", proc.apvts.getRawParameterValue("bypass")->load() < 0.5f); // отменяем первое нажатие
            proc.bypassAll(!all); flash(!all ? ru("Вся педаль выключена") : ru("Педаль включена"));
        }
        else { setBool("bypass", proc.apvts.getRawParameterValue("bypass")->load() < 0.5f); if (proc.apvts.getRawParameterValue("bypassAll")->load() > 0.5f) proc.bypassAll(false); }
        repaint(); return;
    }
    if (arrowL.expanded(6).contains(p) || arrowR.expanded(6).contains(p)) {
        int n = proc.currentPreset + (arrowR.expanded(6).contains(p) ? 1 : -1);
        if (n < 1) { n = PedalProcessor::kNumPresets; }
        if (n > PedalProcessor::kNumPresets) { n = 1; }
        bool ok = proc.loadPreset(n); flash(ok ? juce::String::formatted("P%02d", n) : juce::String::formatted("P%02d", n) + ru(" — пусто"));
        repaint(); return;
    }
    for (int i = 0; i < 4; ++i) for (int f = 0; f < 5; ++f) if (listRow[i][f].contains(p)) { setChoice(fxIdOf[i], f); if (!moduleOn(i)) setBool(onIdOf[i], true); repaint(); return; }
    for (int r = 0; r < 4; ++r) if (menuRow[r].expanded(4, 2).contains(p)) {
        if (r == 0) { setSecondary(!secondaryMode); flash(secondaryMode ? ru("Вторые функции ручек") : juce::String()); }
        else if (r == 1) {
            if (e.mods.isPopupMenu()) { proc.gestureClearAll(); flash(ru("Gesture стёрт")); }
            else { bool was = proc.isGestureRecording(); proc.gestureToggle(); flash(was ? ru("Gesture: играет запись") : ru("Gesture: крути ручки — запись")); }
        }
        else if (r == 2) openFxSetup();
        else { bool ok = proc.savePreset(proc.currentPreset); flash(ok ? ru("Сохранено в ") + juce::String::formatted("P%02d", proc.currentPreset) : ru("Не удалось сохранить")); }
        repaint(); return;
    }
}

void PedalEditor::openFxSetup() {
    auto c = std::make_unique<FxSetup>(proc);
    juce::CallOutBox::launchAsynchronously(std::move(c), menuRow[2].toNearestInt(), this);
}

void PedalEditor::showPresetMenu() {
    juce::PopupMenu m;
    m.addSectionHeader(ru("Пресеты"));
    m.addItem(1000, ru("Сохранить текущий звук в ") + juce::String::formatted("P%02d", proc.currentPreset));
    m.addSeparator();
    for (int i = 1; i <= PedalProcessor::kNumPresets; ++i)
        m.addItem(i, juce::String::formatted("P%02d", i) + (proc.presetExists(i) ? "" : ru("  (пусто)")), true, i == proc.currentPreset);
    juce::Component::SafePointer<PedalEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int r) {
        if (!safe || r == 0) return;
        if (r == 1000) { safe->proc.savePreset(safe->proc.currentPreset); safe->flash(ru("Сохранено")); }
        else { bool ok = safe->proc.loadPreset(r); safe->flash(juce::String::formatted("P%02d", r) + (ok ? juce::String() : ru(" — пусто"))); }
        safe->repaint();
    });
}

void PedalEditor::showNamMenu() {
    juce::PopupMenu m;
    const bool on = proc.apvts.getRawParameterValue("namOn")->load() > 0.5f;
    m.addSectionHeader(ru("Слепки настоящей педали (NAM)"));
    if (proc.namLoading()) m.addItem(-1, ru("Загружаю…"), false);
    else for (int b = 0; b < ccnam::NumBanks; ++b) {
        int c = proc.namCount(b);
        m.addItem(-1, juce::String(ccnam::bankName(b)) + ": " + (c > 0 ? juce::String(c) + ru(" слепков") : ru("нет — встроенный алгоритм")), false);
    }
    m.addSeparator();
    m.addItem(1, ru("Использовать слепки"), true, on);
    m.addItem(2, ru("Открыть папку со слепками"));
    m.addItem(3, ru("Выбрать другую папку…"));
    m.addItem(4, ru("Перезагрузить слепки"));
    m.addItem(5, ru("Что найдено (отчёт)"));
    m.addSeparator();
    m.addItem(6, ru("Скачать слепки: TONE3000 (Chroma Console)"));
    juce::Component::SafePointer<PedalEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&namBtn), [safe](int r) {
        if (!safe || r <= 0) return;
        auto& pr = safe->proc;
        if (r == 1) { if (auto* p = pr.apvts.getParameter("namOn")) p->setValueNotifyingHost(p->getValue() > 0.5f ? 0.f : 1.f); }
        else if (r == 2) pr.namFolder().startAsProcess();
        else if (r == 3) {
            safe->chooser = std::make_unique<juce::FileChooser>(ru("Папка со слепками .nam"), pr.namFolder());
            safe->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc) {
                if (!safe) return;
                auto f = fc.getResult();
                if (f.isDirectory()) { safe->proc.setNamFolder(f); safe->flash(ru("Загружаю слепки…")); }
            });
        }
        else if (r == 4) { pr.reloadNam(); safe->flash(ru("Загружаю слепки…")); }
        else if (r == 5) {
            auto rep = pr.namReport();
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, ru("Слепки NAM"),
                ru("Папка: ") + pr.namFolder().getFullPathName() + "\n\n" + (rep.isEmpty() ? ru("Пусто") : rep)
                + ru("\nИмена файлов вида ChromaConsole_Red_T05_A09.nam: цвет или название эффекта, T — TILT, A — AMOUNT."));
        }
        else if (r == 6) juce::URL("https://www.tone3000.com/tones/chroma-console-blue-howl-6684").launchInDefaultBrowser();
    });
}

void PedalEditor::timerCallback() {
    // MIDI и смена слепка — короткая подсказка сверху
    if (auto mt = proc.lastMidi(); mt.isNotEmpty() && mt != lastMidiShown) { lastMidiShown = mt; flash("MIDI " + mt); }
    for (int s = 0; s < 2; ++s) {
        auto nm = proc.namActiveName(s);
        if (nm != lastNamName[s]) { lastNamName[s] = nm; if (nm.isNotEmpty()) flash("NAM: " + nm); }
    }
    phase += 1.f / 30.f;
    // долгое удержание TAP — запись Capture
    if (tapHolding && !captureRecording && juce::Time::getMillisecondCounterHiRes() - tapDownTime > 600) {
        proc.captureStart(); captureRecording = true; flash(ru("Capture: запись… отпусти, чтобы зациклить"));
    }
    for (int k = 0; k < kNumKnobs; ++k) {
        bool a = proc.gestureActive(k);
        if (a != primary[k].showGesture || a) { primary[k].showGesture = a; primary[k].gestureValue = proc.gestureValue(k); primary[k].repaint(); }
    }
   #if JucePlugin_Build_Standalone
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* h = juce::StandalonePluginHolder::getInstance()) {
            auto in = h->deviceManager.getAudioDeviceSetup().inputDeviceName;
            builtInMic = in.containsIgnoreCase("MacBook") || in.containsIgnoreCase("Built-in") || in.containsIgnoreCase("Microphone") || in.isEmpty();
            // гитара через интерфейс — включаем вход сразу; встроенный микрофон оставляем выключенным, чтобы не было завывания
            if (!builtInMic && (bool)h->getMuteInputValue().getValue()) h->getMuteInputValue().setValue(false);
            inputMuted = (bool)h->getMuteInputValue().getValue();
        }
   #endif
    playBtn.setButtonText(proc.isFilePlaying() ? ru("■ Стоп") : ru("▶ Играть"));
    playBtn.setEnabled(proc.hasFile());
    if (flashTicks > 0) --flashTicks;
    repaint();
}
