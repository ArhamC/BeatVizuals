#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "VisualEngine.h"
#include "Look.h"

class BeatVizEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit BeatVizEditor (BeatVizProcessor&);
    ~BeatVizEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct LabelledSlider
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setUpSlider (LabelledSlider&, const juce::String& paramId, const juce::String& name);
    void setUpTextField (juce::TextEditor&, const juce::String& prop, const juce::String& placeholder);

    // Look / layout state, stored in the plugin state so FL saves it with the project.
    juce::var getProp (const juce::Identifier& id, const juce::var& fallback) const;
    void setProp (const juce::Identifier& id, const juce::var& value);
    void applyLook (const Look& look);
    juce::Rectangle<int> canvasBounds() const;

    void onRecClicked();
    void updateRecordingUi();
    SpectrumAnalyzer::Settings currentAnalysisSettings() const;

    BeatVizProcessor& proc;
    VisualEngine engine;
    Look look;
    juce::Random rng;

    juce::TextEditor titleEdit, artistEdit;
    juce::ComboBox themeBox, aspectBox, recBarsBox;
    juce::TextButton randomButton { "Randomize" }, recButton { "REC" }, showButton { "Show file" };
    juce::Label status;
    LabelledSlider barsSlider, releaseSlider, floorSlider, tiltSlider;

    juce::Rectangle<int> previewArea;
    std::vector<float> pullBuffer;
    double lastFrameMs = 0.0;
    juce::File lastExport;
    bool ffmpegMissing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatVizEditor)
};
