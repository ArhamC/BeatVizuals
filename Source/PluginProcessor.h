#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SampleFifo.h"
#include "VisualEngine.h"
#include "FlpTimeline.h"

class VideoExporter;

namespace ParamIDs
{
    inline constexpr auto bars    = "bars";     // number of spectrum bars
    inline constexpr auto release = "release";  // bar fall time, ms
    inline constexpr auto floorDb = "floor";    // bottom of the display, dB
    inline constexpr auto tilt    = "tilt";     // dB/octave slope around 1 kHz
}

// Pass-through effect: audio leaves exactly as it came in. A mono mix goes into a
// FIFO for the live view, and when armed, stereo audio is captured for N bars
// starting the moment FL starts playing, for the video exporter.
class BeatVizProcessor : public juce::AudioProcessor
{
public:
    enum class RecState { idle, armed, recording, done };

    struct Recording
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        TransportInfo start;
    };

    BeatVizProcessor();
    ~BeatVizProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    SampleFifo& getFifo() noexcept { return fifo; }
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }
    TransportInfo getTransport() const noexcept;

    // Recording (message thread). Arm, then the audio thread starts on FL's play
    // and stops after `bars` bars or when playback stops.
    void armRecording (int bars);
    void cancelRecording();
    void stopRecordingEarly();
    RecState getRecState() const noexcept { return (RecState) recState.load(); }
    float getRecProgress() const noexcept;
    Recording takeRecording();        // valid once state is done; returns to idle

    // The export runs here rather than in the editor so closing the window doesn't cancel it.
    void startExport (std::unique_ptr<VideoExporter> job);
    VideoExporter* getExporter() noexcept { return exporter.get(); }

    // FL project whose channels/patterns drive the track lanes (message thread only).
    juce::Result loadProject (const juce::File& file);
    void clearProject();
    void reloadProjectIfChanged();
    std::shared_ptr<const FlpTimeline> getTimeline() const { return timeline; }
    juce::File getProjectFile() const;

    juce::AudioProcessorValueTreeState params;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void captureForRecording (const juce::AudioBuffer<float>& buffer, bool hostPlaying, bool hasHostPosition);

    SampleFifo fifo;
    std::atomic<double> currentSampleRate { 44100.0 };

    // Latest host transport, written on the audio thread.
    std::atomic<double> hostBpm { 120.0 }, hostPpq { 0.0 };
    std::atomic<bool>   hostPlaying { false };
    std::atomic<int>    hostBeatsPerBar { 4 }, hostDenominator { 4 };

    // Recording.
    std::atomic<int> recState { (int) RecState::idle };
    std::atomic<int> recBars { 4 };
    std::atomic<int> recWritten { 0 }, recTarget { 1 };
    juce::AudioBuffer<float> recBuffer;
    TransportInfo recStart;           // written by the audio thread before state becomes `recording`

    std::unique_ptr<VideoExporter> exporter;

    std::shared_ptr<const FlpTimeline> timeline;
    juce::Time timelineFileTime;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatVizProcessor)
};
