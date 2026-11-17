#pragma once

#include <juce_graphics/juce_graphics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <vector>

// A colour scheme plus a couple of style switches for the poster scene.
struct Look
{
    juce::String name;
    juce::Colour bg, bg2, card, ink, accent, accent2, muted;
    int barStyle  = 0;   // 0 bars, 1 mirrored, 2 blocks
    int ringStyle = 0;   // 0 scope ring, 1 spectrum burst

    static constexpr int numBarStyles  = 3;
    static constexpr int numRingStyles = 2;

    static const std::vector<Look>& builtIns();
    static Look random (juce::Random& rng);

    juce::ValueTree toTree() const;
    static Look fromTree (const juce::ValueTree& tree, const Look& fallback);
};
