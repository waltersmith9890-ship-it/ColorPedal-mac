#pragma once
#include "PluginProcessor.h"

// Ручка-«колпачок» как на педали: цветной колпачок, белая риска, шкала вокруг
class PedalLook : public juce::LookAndFeel_V4 {
public:
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
};

class PedalKnob : public juce::Slider {
public:
    PedalKnob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {
        setRotaryParameters(juce::degreesToRadians(225.f), juce::degreesToRadians(495.f), true);
        setMouseDragSensitivity(220);
        setVelocityBasedMode(false);
        setDoubleClickReturnValue(true, 0.5);
    }
    juce::Colour cap { juce::Colours::red };
    bool showGesture = false; float gestureValue = 0;  // где сейчас «записанная» ручка
};

class PedalEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PedalEditor(PedalProcessor&);
    ~PedalEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setSecondary(bool on);
    void openFxSetup();
    void showPresetMenu();
    void flash(const juce::String& msg);
    int fxOf(int module) const;
    bool moduleOn(int module) const;
    void setChoice(const char* id, int v);
    void setBool(const char* id, bool v);

    PedalProcessor& proc;
    PedalLook look;
    PedalKnob primary[kNumKnobs], secondary[kNumKnobs];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> primAtt[kNumKnobs], secAtt[kNumKnobs];
    juce::TextButton openBtn, playBtn, exportBtn, namBtn;
    void showNamMenu();
    juce::String lastMidiShown, lastNamName[2];
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String fileLabel, flashText; int flashTicks = 0; float exportProgress = -1.f;

    bool secondaryMode = false;
    // области интерфейса
    juce::Rectangle<float> body, ledBtn[4], listRow[4][5], menuRow[4], tapSw, bypassSw, bars, arrowL, arrowR;
    juce::Point<float> knobCentre[kNumKnobs];
    double tapDownTime = 0; bool tapHolding = false, captureRecording = false;
    double ledDownTime[4] = {}; int ledDown = -1;
    double bypassDownTime = 0;
    float phase = 0;
    bool builtInMic = false, inputMuted = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PedalEditor)
};
