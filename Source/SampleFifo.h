#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <algorithm>

// Single-producer / single-consumer lock-free sample queue.
// The audio thread pushes mono samples; the UI thread pulls them for analysis.
// If the UI falls behind, new samples are dropped instead of blocking audio.
class SampleFifo
{
public:
    void push (const float* data, int numSamples) noexcept
    {
        int start1, size1, start2, size2;
        fifo.prepareToWrite (numSamples, start1, size1, start2, size2);

        if (size1 > 0) std::copy (data, data + size1, buffer.begin() + start1);
        if (size2 > 0) std::copy (data + size1, data + size1 + size2, buffer.begin() + start2);

        fifo.finishedWrite (size1 + size2);
    }

    int pull (float* dest, int maxSamples) noexcept
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead (maxSamples, start1, size1, start2, size2);

        if (size1 > 0) std::copy (buffer.begin() + start1, buffer.begin() + start1 + size1, dest);
        if (size2 > 0) std::copy (buffer.begin() + start2, buffer.begin() + start2 + size2, dest + size1);

        fifo.finishedRead (size1 + size2);
        return size1 + size2;
    }

private:
    static constexpr int capacity = 1 << 15;
    juce::AbstractFifo fifo { capacity };
    std::array<float, capacity> buffer {};
};
