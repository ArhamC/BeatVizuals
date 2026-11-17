// Prints the lanes BeatViz would build from an FL project: names and note starts
// (in 16th-note steps). Handy for checking a project before loading it in FL.
//   flp_dump "C:\path\to\song.flp"
#include <juce_core/juce_core.h>
#include "../Source/FlpTimeline.h"
#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cout << "usage: flp_dump <project.flp>\n";
        return 1;
    }

    FlpTimeline tl;
    const auto result = FlpTimeline::load (juce::File (juce::String (juce::CharPointer_UTF8 (argv[1]))), tl);
    if (result.failed())
    {
        std::cout << result.getErrorMessage() << "\n";
        return 2;
    }

    std::cout << tl.fileName << "  tempo " << tl.tempo
              << (tl.looping ? "  pattern loop of " + juce::String (tl.loopLength / 4.0) + " bars" : juce::String ("  song"))
              << "\n";

    for (const auto& lane : tl.lanes)
    {
        juce::String steps;
        for (size_t i = 0; i < lane.notes.size() && i < 24; ++i)
            steps << juce::String (lane.notes[i].start * 4.0, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << " ";
        std::cout << "  " << lane.name.paddedRight (' ', 18) << juce::String ((int) lane.notes.size()).paddedLeft (' ', 4)
                  << " notes  @ " << steps << (lane.notes.size() > 24 ? "..." : "") << "\n";
    }
    return 0;
}
