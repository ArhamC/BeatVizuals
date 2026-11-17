#include "SpectrumAnalyzer.h"
#include <cmath>

namespace
{
    constexpr float peakHoldSeconds = 0.6f;
    constexpr float peakFallPerSec  = 0.5f;  // fraction of full height per second
    // A Hann window halves the average amplitude; undo that so a full-scale sine reads ~0 dB.
    constexpr float hannGainCorrection = 2.0f;
}

SpectrumAnalyzer::SpectrumAnalyzer()
    : history ((size_t) fftSize, 0.0f),
      fftData ((size_t) fftSize * 2, 0.0f)
{
}

void SpectrumAnalyzer::pushSamples (const float* data, int numSamples)
{
    if (numSamples <= 0)
        return;

    hasNewData = true;

    if (numSamples >= fftSize)
    {
        std::copy (data + numSamples - fftSize, data + numSamples, history.begin());
        return;
    }

    // Slide the window left and append the new samples at the end.
    std::move (history.begin() + numSamples, history.end(), history.begin());
    std::copy (data, data + numSamples, history.end() - numSamples);
}

void SpectrumAnalyzer::computeTargets (const Settings& s)
{
    std::copy (history.begin(), history.end(), fftData.begin());
    std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);

    window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

    const int numBins   = fftSize / 2;
    const float binHz   = (float) (s.sampleRate / fftSize);
    const float maxFreq = maxFreqFor (s.sampleRate);
    const float norm    = hannGainCorrection / (float) numBins;

    auto magnitudeAt = [&] (float freq)
    {
        // Linear interpolation between bins, for bars narrower than one bin (the bass end).
        const float pos = juce::jlimit (0.0f, (float) (numBins - 2), freq / binHz);
        const int   i   = (int) pos;
        const float t   = pos - (float) i;
        return fftData[(size_t) i] * (1.0f - t) + fftData[(size_t) i + 1] * t;
    };

    for (int b = 0; b < s.numBars; ++b)
    {
        const float fLo = minFreq * std::pow (maxFreq / minFreq, (float) b       / (float) s.numBars);
        const float fHi = minFreq * std::pow (maxFreq / minFreq, (float) (b + 1) / (float) s.numBars);

        const int kLo = (int) std::ceil  (fLo / binHz);
        const int kHi = (int) std::floor (fHi / binHz);

        float mag;
        if (kHi - kLo >= 1)
        {
            mag = 0.0f;
            for (int k = juce::jmax (1, kLo); k <= juce::jmin (kHi, numBins - 1); ++k)
                mag = juce::jmax (mag, fftData[(size_t) k]);
        }
        else
        {
            mag = magnitudeAt (std::sqrt (fLo * fHi));
        }

        const float centre = std::sqrt (fLo * fHi);
        const float tiltDb = s.tiltDbOct * std::log2 (centre / 1000.0f);
        const float db     = juce::Decibels::gainToDecibels (mag * norm, -200.0f) + tiltDb;

        targets[(size_t) b] = juce::jlimit (0.0f, 1.0f, juce::jmap (db, s.floorDb, 0.0f, 0.0f, 1.0f));
    }
}

bool SpectrumAnalyzer::update (const Settings& s, float dt)
{
    bool fresh = false;
    if ((int) levels.size() != s.numBars)
    {
        targets .assign ((size_t) s.numBars, 0.0f);
        levels  .assign ((size_t) s.numBars, 0.0f);
        peaks   .assign ((size_t) s.numBars, 0.0f);
        peakHold.assign ((size_t) s.numBars, 0.0f);
        hasNewData = true;
    }

    if (hasNewData)
    {
        computeTargets (s);
        hasNewData = false;
        fresh = true;
        timeSinceData = 0.0f;
    }
    else if ((timeSinceData += dt) > 0.15f)
    {
        // Large host buffers can skip a frame or two; only after a real gap
        // (plugin bypassed, project stopped) do the bars fall to zero.
        std::fill (targets.begin(), targets.end(), 0.0f);
    }

    const float fall = dt / juce::jmax (0.001f, s.releaseMs * 0.001f);

    for (size_t b = 0; b < levels.size(); ++b)
    {
        // Instant attack so kicks hit hard; linear release controlled by the Release knob.
        levels[b] = juce::jmax (targets[b], levels[b] - fall);

        if (levels[b] >= peaks[b])
        {
            peaks[b]    = levels[b];
            peakHold[b] = peakHoldSeconds;
        }
        else if ((peakHold[b] -= dt) <= 0.0f)
        {
            peaks[b] = juce::jmax (levels[b], peaks[b] - peakFallPerSec * dt);
        }
    }

    return fresh;
}

float SpectrumAnalyzer::bandPowerDb (float loHz, float hiHz, double sampleRate) const
{
    const int   numBins = fftSize / 2;
    const float binHz   = (float) (sampleRate / fftSize);
    const float norm    = hannGainCorrection / (float) numBins;

    const int k0 = juce::jlimit (1, numBins - 1, (int) (loHz / binHz));
    const int k1 = juce::jlimit (k0, numBins - 1, (int) (hiHz / binHz));

    float sum = 0.0f;
    for (int k = k0; k <= k1; ++k)
    {
        const float m = fftData[(size_t) k] * norm;
        sum += m * m;
    }
    return 10.0f * std::log10 (sum + 1.0e-12f);
}
