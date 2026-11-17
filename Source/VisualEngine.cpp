#include "VisualEngine.h"
#include <cmath>

namespace
{
    constexpr double noteMemorySeconds = 16.0;  // longest lane window we ever draw
    constexpr float  hitThresholdDb    = 6.0f;  // energy jump over the band average that counts as a hit
    constexpr float  releaseDb         = 1.5f;  // note ends when energy falls back to within this of average
    constexpr double minGapSeconds     = 0.09;  // no two hits in one lane closer than this
    constexpr double maxNoteSeconds    = 0.5;
}

const char* VisualEngine::laneName (int lane)
{
    static const char* names[] = { "KICK", "LOW", "SNARE", "HATS" };
    return names[juce::jlimit (0, numLanes - 1, lane)];
}

void VisualEngine::setFrameRate (double fps)
{
    waveformCapacity = (size_t) juce::jmax (30.0, fps * 4.0);   // four seconds of history
}

void VisualEngine::push (const float* data, int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
        framePeak = juce::jmax (framePeak, std::abs (data[i]));

    spectrum.pushSamples (data, numSamples);
}

void VisualEngine::update (const SpectrumAnalyzer::Settings& s, float dt)
{
    time += dt;
    const bool fresh = spectrum.update (s, dt);

    waveform.push_back (juce::jmin (1.0f, framePeak));
    while (waveform.size() > waveformCapacity)
        waveform.pop_front();

    const float peakDb = juce::Decibels::gainToDecibels (framePeak, -120.0f);
    levelDb = juce::jmax (peakDb, levelDb - dt * 40.0f);  // 40 dB/s meter fall
    framePeak = 0.0f;

    for (auto& lane : lanes)
    {
        if (fresh)
            detectHits (lane, spectrum.bandPowerDb (lane.lo, lane.hi, s.sampleRate), s.floorDb, dt);

        lane.pulse *= std::exp (-dt / 0.15f);

        while (! lane.notes.empty() && lane.notes.front().end < time - noteMemorySeconds)
            lane.notes.pop_front();
    }
}

void VisualEngine::detectHits (Lane& lane, float energyDb, float floorDb, float dt)
{
    const float above = energyDb - lane.average;
    lane.average += (energyDb - lane.average) * (1.0f - std::exp (-dt / 0.35f));

    if (! lane.active)
    {
        const bool loudEnough = energyDb > floorDb + 18.0f;

        if (above > hitThresholdDb && loudEnough && time - lane.lastOn > minGapSeconds)
        {
            const float velocity = juce::jlimit (0.2f, 1.0f, above / 18.0f);
            lane.notes.push_back ({ time, time, velocity });
            lane.active = true;
            lane.lastOn = time;
            lane.pulse  = juce::jmax (lane.pulse, 0.5f + 0.5f * velocity);
        }
    }
    else
    {
        auto& note = lane.notes.back();
        note.end = time;

        if (above < releaseDb || note.end - note.start > maxNoteSeconds)
            lane.active = false;
    }
}
