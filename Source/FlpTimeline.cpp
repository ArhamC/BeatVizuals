#include "FlpTimeline.h"
#include <algorithm>
#include <cstring>
#include <map>

// FL project files are a stream of tagged events. The id's range sets the payload:
// <64 one byte, <128 two bytes, <192 four bytes, else a 7-bit varint length + bytes.
namespace
{
    constexpr int WORD = 64, DWORD = 128, TEXT = 192, DATA = 208;

    enum : int
    {
        evChannelNew   = WORD + 0,
        evPatternNew   = WORD + 1,
        evTempo        = DWORD + 28,     // BPM * 1000
        evPluginName   = TEXT + 11,      // channel display name
        evInternalName = TEXT + 9,       // e.g. "FLEX", "Fruity Wrapper"
        evSamplePath   = TEXT + 4,
        evNotes        = DATA + 16,      // 24-byte note records for the current pattern
        evPlaylist     = DATA + 25,      // playlist items for the current arrangement
    };

    struct RawNote { uint32_t pos, length; int channel, key; uint8_t velocity; };
    struct RawItem { uint32_t pos, length; int pattern; };
    struct RawChannel { juce::String name, plugin, sample; };

    uint16_t u16 (const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }
    uint32_t u32 (const uint8_t* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }

    juce::String decodeText (const uint8_t* p, size_t size)
    {
        if (size > 1 && p[1] == 0)   // FL 11.5+ writes UTF-16LE
        {
            std::vector<juce::juce_wchar> chars;
            for (size_t i = 0; i + 1 < size; i += 2)
                if (auto c = (juce::juce_wchar) u16 (p + i); c != 0)
                    chars.push_back (c);
            chars.push_back (0);
            return juce::String (juce::CharPointer_UTF32 (chars.data()));
        }
        return juce::String::fromUTF8 ((const char*) p, (int) size).trimCharactersAtEnd (juce::String::charToString (0));
    }

    juce::String cleanName (const RawChannel& c, int index)
    {
        auto name = c.name.isNotEmpty() ? c.name : c.plugin;
        if (name.isEmpty() && c.sample.isNotEmpty())
            name = juce::File::createFileWithoutCheckingPath (c.sample.replaceCharacter ('\\', '/')).getFileNameWithoutExtension();
        return name.isNotEmpty() ? name.trim() : "Channel " + juce::String (index + 1);
    }
}

juce::Result FlpTimeline::load (const juce::File& file, FlpTimeline& out)
{
    juce::MemoryBlock block;
    if (! file.loadFileAsData (block))
        return juce::Result::fail ("Couldn't read " + file.getFileName());

    const auto* d = static_cast<const uint8_t*> (block.getData());
    const size_t total = block.getSize();

    if (total < 22 || std::memcmp (d, "FLhd", 4) != 0 || std::memcmp (d + 14, "FLdt", 4) != 0)
        return juce::Result::fail (file.getFileName() + " isn't an FL Studio project.");

    const double filePpq = juce::jmax (1, (int) u16 (d + 12));
    const size_t end = juce::jmin (total, (size_t) 22 + u32 (d + 18));

    std::map<int, RawChannel> channels;
    std::map<int, std::vector<RawNote>> patterns;
    std::vector<RawItem> playlist;
    double tempo = 0.0;
    int currentChannel = -1, currentPattern = -1;

    for (size_t i = 22; i < end;)
    {
        const int id = d[i++];
        uint32_t value = 0;
        const uint8_t* payload = nullptr;
        size_t size = 0;

        if (id < WORD)       { if (i + 1 > end) break; value = d[i];        i += 1; }
        else if (id < DWORD) { if (i + 2 > end) break; value = u16 (d + i); i += 2; }
        else if (id < TEXT)  { if (i + 4 > end) break; value = u32 (d + i); i += 4; }
        else
        {
            int shift = 0;
            while (i < end)
            {
                const uint8_t b = d[i++];
                size |= (size_t) (b & 0x7f) << shift;
                shift += 7;
                if ((b & 0x80) == 0 || shift > 28) break;
            }
            if (i + size > end) break;
            payload = d + i;
            i += size;
        }

        switch (id)
        {
            case evTempo:      tempo = value / 1000.0; break;
            case evChannelNew: currentChannel = (int) value; channels[currentChannel]; break;
            case evPatternNew: currentPattern = (int) value; patterns[currentPattern]; break;

            case evPluginName:
                if (currentChannel >= 0 && channels[currentChannel].name.isEmpty())
                    channels[currentChannel].name = decodeText (payload, size);
                break;
            case evInternalName:
                if (currentChannel >= 0 && channels[currentChannel].plugin.isEmpty())
                    channels[currentChannel].plugin = decodeText (payload, size);
                break;
            case evSamplePath:
                if (currentChannel >= 0)
                    channels[currentChannel].sample = decodeText (payload, size);
                break;

            case evNotes:
                if (currentPattern >= 0)
                    for (size_t off = 0; off + 24 <= size; off += 24)
                    {
                        const auto* n = payload + off;
                        patterns[currentPattern].push_back ({ u32 (n), u32 (n + 8), (int) u16 (n + 6), (int) u16 (n + 12), n[21] });
                    }
                break;

            case evPlaylist:
            {
                const size_t stride = (size % 60 == 0) ? 60 : 32;   // FL 21+ uses 60-byte items
                for (size_t off = 0; off + stride <= size; off += stride)
                {
                    const auto* it = payload + off;
                    const int base = u16 (it + 4), index = u16 (it + 6);
                    if (index > base)   // pattern clip (audio/automation clips have index <= base)
                        playlist.push_back ({ u32 (it), u32 (it + 8), index - base });
                }
                break;
            }
            default: break;
        }
    }

    // Lay every note out on the song timeline, in quarter notes.
    std::map<int, std::vector<Note>> byChannel;
    auto addNote = [&] (const RawNote& n, double offsetTicks)
    {
        byChannel[n.channel].push_back ({ (offsetTicks + n.pos) / filePpq,
                                          juce::jmax (1u, n.length) / filePpq,
                                          n.key,
                                          juce::jlimit (0.05f, 1.0f, n.velocity / 128.0f) });
    };

    FlpTimeline t;
    t.fileName = file.getFileName();
    t.tempo = tempo;

    if (! playlist.empty())
    {
        for (const auto& item : playlist)
            if (auto p = patterns.find (item.pattern); p != patterns.end())
                for (const auto& n : p->second)
                    if (item.length == 0 || n.pos < item.length)   // clip trimmed shorter than the pattern
                        addNote (n, item.pos);
    }
    else
    {
        // Pattern mode only: loop the first pattern that has notes, rounded up to whole bars.
        for (const auto& [id, notes] : patterns)
        {
            if (notes.empty()) continue;
            uint32_t last = 0;
            for (const auto& n : notes) { addNote (n, 0); last = juce::jmax (last, n.pos + n.length); }
            t.looping = true;
            t.loopLength = juce::jmax (4.0, std::ceil (last / filePpq / 4.0) * 4.0);
            break;
        }
    }

    for (auto& [channel, notes] : byChannel)
    {
        if ((int) t.lanes.size() >= maxLanes) break;
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        const auto raw = channels.count (channel) ? channels[channel] : RawChannel {};
        t.lanes.push_back ({ cleanName (raw, channel), channel, std::move (notes) });
    }

    if (t.lanes.empty())
        return juce::Result::fail (file.getFileName() + " has no notes in its patterns.");

    out = std::move (t);
    return juce::Result::ok();
}
