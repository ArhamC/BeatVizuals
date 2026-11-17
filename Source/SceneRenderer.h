#pragma once

#include <juce_graphics/juce_graphics.h>
#include "Look.h"
#include "VisualEngine.h"
#include "FlpTimeline.h"
#include <memory>

struct SceneInfo
{
    Look          look;
    juce::String  title, artist;
    TransportInfo transport;
    float         floorDb = -78.0f;
    std::shared_ptr<const FlpTimeline> timeline;   // when set, lanes come from the FL project instead of the audio
};

// Draws the poster: title, spectrum, drum-lane track view, waveform, scope ring and
// beat counter. Lays itself out for portrait (9:16, 4:5, 1:1) or landscape (16:9).
// Pure drawing, no state: safe to call from the message thread or the export thread.
namespace SceneRenderer
{
    void draw (juce::Graphics& g, juce::Rectangle<float> canvas, const VisualEngine& engine, const SceneInfo& info);
}
