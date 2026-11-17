#pragma once

#include "SpectrumAnalyzer.h"
#include <array>
#include <deque>

// Where the song is, as far as the visuals care.
struct TransportInfo
{
    double bpm         = 120.0;
    double ppq         = 0.0;    // position in quarter notes
    bool   playing     = false;
    int    beatsPerBar = 4;
};

struct LaneNote
{
    double start = 0.0, end = 0.0;   // engine time, seconds
    float  velocity = 0.0f;          // 0..1
};

// Everything the poster scene draws, derived from audio one frame at a time.
// The live editor feeds it from the FIFO; the video exporter feeds it from the
// recorded buffer at the export frame rate, so both produce the same picture.
class VisualEngine
{
public:
    static constexpr int numLanes = 4;
    static const char* laneName (int lane);

    void setFrameRate (double fps);
    void push (const float* data, int numSamples);
    void update (const SpectrumAnalyzer::Settings& settings, float deltaSeconds);

    const SpectrumAnalyzer& getSpectrum() const noexcept       { return spectrum; }
    double getTime() const noexcept                             { return time; }
    const std::deque<float>& getWaveform() const noexcept      { return waveform; }
    size_t getWaveformCapacity() const noexcept                 { return waveformCapacity; }
    const std::deque<LaneNote>& getNotes (int lane) const       { return lanes[(size_t) lane].notes; }
    float getLanePulse (int lane) const                         { return lanes[(size_t) lane].pulse; }
    float getKickPulse() const noexcept                         { return lanes[0].pulse; }
    float getLevelDb() const noexcept                           { return levelDb; }

private:
    struct Lane
    {
        float lo, hi;                 // band edges, Hz
        float average  = -120.0f;     // slow-moving band energy, dB
        bool  active   = false;
        double lastOn  = -10.0;
        float pulse    = 0.0f;        // flashes to 1 on a hit, decays
        std::deque<LaneNote> notes;
    };

    void detectHits (Lane& lane, float energyDb, float floorDb, float dt);

    SpectrumAnalyzer spectrum;
    std::array<Lane, numLanes> lanes { { { 35.0f, 110.0f }, { 110.0f, 300.0f },
                                         { 1500.0f, 4000.0f }, { 7000.0f, 16000.0f } } };

    std::deque<float> waveform;       // one peak value per frame, newest at the back
    size_t waveformCapacity = 240;
    float  framePeak = 0.0f;
    float  levelDb   = -120.0f;
    double time      = 0.0;
};
