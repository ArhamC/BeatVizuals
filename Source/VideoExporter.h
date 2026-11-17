#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "SceneRenderer.h"
#include <array>

struct AspectPreset
{
    const char* label;
    int width, height;
};

inline const std::array<AspectPreset, 4>& aspectPresets()
{
    static const std::array<AspectPreset, 4> presets { {
        { "9:16", 1080, 1920 }, { "16:9", 1920, 1080 }, { "1:1", 1080, 1080 }, { "4:5", 1080, 1350 } } };
    return presets;
}

// Renders a recorded take to MP4 on a background thread: replays the audio through a
// fresh VisualEngine at the video frame rate, draws each frame offscreen, writes JPEG
// frames plus a WAV to a temp folder, then has ffmpeg mux them into H.264 + AAC.
class VideoExporter : public juce::Thread
{
public:
    struct Job
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        SceneInfo scene;                         // transport = position where recording started
        SpectrumAnalyzer::Settings analysis;
        int width = 1080, height = 1920, fps = 30;
        juce::File ffmpeg, output;
    };

    explicit VideoExporter (Job job);
    ~VideoExporter() override;

    void run() override;

    float getProgress() const noexcept   { return progress.load(); }
    bool  isFinished() const noexcept    { return finished.load(); }
    bool  didSucceed() const noexcept    { return succeeded.load(); }
    juce::String getMessage() const;     // valid once finished
    const juce::File& getOutput() const noexcept { return job.output; }

    static juce::File findFfmpeg();
    static juce::File defaultOutputFile (const juce::String& title);

private:
    bool renderFrames (const juce::File& dir);
    bool writeWav (const juce::File& file);
    bool runFfmpeg (const juce::File& dir, const juce::File& wav);
    void finish (bool ok, const juce::String& message);

    Job job;
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finished { false }, succeeded { false };
    juce::String resultMessage;
    mutable juce::CriticalSection messageLock;
};
