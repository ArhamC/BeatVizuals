#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// Note timing read straight from an FL Studio project (.flp): one lane per channel
// that has notes, named as in FL's Channel rack, with every note's position in
// quarter notes. Positions line up with FL's playhead (the host's PPQ position).
struct FlpTimeline
{
    struct Note
    {
        double start  = 0.0;   // quarter notes from song start (or pattern start when looping)
        double length = 0.0;   // quarter notes
        int    key    = 60;
        float  velocity = 0.8f;
    };

    struct Lane
    {
        juce::String name;
        int channel = 0;
        std::vector<Note> notes;   // sorted by start
    };

    juce::String fileName;
    double tempo = 0.0;
    std::vector<Lane> lanes;
    bool   looping = false;        // no playlist: the first pattern repeats
    double loopLength = 0.0;       // quarter notes, when looping

    bool isEmpty() const noexcept { return lanes.empty(); }

    static constexpr int maxLanes = 8;

    // Reads `file`. On success fills `out` and returns ok; otherwise a message saying why.
    static juce::Result load (const juce::File& file, FlpTimeline& out);
};
