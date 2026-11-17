#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>

// Spectrum analyser. Feed it samples, call update() once per frame, then read
// getLevels()/getPeaks(): one 0..1 value per log-spaced bar.
// Not thread-safe: use one instance per thread (live UI and offline render each own one).
class SpectrumAnalyzer
{
public:
    static constexpr int fftOrder = 12;              // 4096 points ≈ 10.8 Hz bins at 44.1 kHz
    static constexpr int fftSize  = 1 << fftOrder;

    struct Settings
    {
        int   numBars    = 64;
        float releaseMs  = 350.0f;
        float floorDb    = -78.0f;
        float tiltDbOct  = 3.0f;
        double sampleRate = 44100.0;
    };

    SpectrumAnalyzer();

    void pushSamples (const float* data, int numSamples);

    // Returns true if a fresh FFT was computed this frame (new audio arrived).
    bool update (const Settings& settings, float deltaSeconds);

    const std::vector<float>& getLevels()  const noexcept { return levels; }
    const std::vector<float>& getPeaks()   const noexcept { return peaks; }
    const std::vector<float>& getHistory() const noexcept { return history; }  // last fftSize samples, oldest first

    // Total power between two frequencies in the most recent FFT, in dB (0 dB ≈ full-scale sine).
    float bandPowerDb (float loHz, float hiHz, double sampleRate) const;

    static constexpr float minFreq = 20.0f;
    static float maxFreqFor (double sampleRate) { return (float) juce::jmin (20000.0, sampleRate * 0.5); }

private:
    void computeTargets (const Settings& s);

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };

    std::vector<float> history;     // last fftSize samples, oldest first
    std::vector<float> fftData;     // 2 * fftSize scratch; holds magnitudes after a transform
    std::vector<float> targets, levels, peaks, peakHold;
    bool hasNewData = false;
    float timeSinceData = 0.0f;
};
