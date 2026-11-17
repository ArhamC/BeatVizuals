#include "Look.h"

namespace
{
    Look make (const char* name, juce::uint32 bg, juce::uint32 bg2, juce::uint32 card, juce::uint32 ink,
               juce::uint32 accent, juce::uint32 accent2, juce::uint32 muted, int barStyle, int ringStyle)
    {
        Look l;
        l.name = name;
        l.bg = juce::Colour (bg);         l.bg2 = juce::Colour (bg2);
        l.card = juce::Colour (card);     l.ink = juce::Colour (ink);
        l.accent = juce::Colour (accent); l.accent2 = juce::Colour (accent2);
        l.muted = juce::Colour (muted);
        l.barStyle = barStyle;
        l.ringStyle = ringStyle;
        return l;
    }

    const juce::Identifier lookId ("look");
}

const std::vector<Look>& Look::builtIns()
{
    static const std::vector<Look> looks {
        make ("Bubblegum", 0xfffbe9ef, 0xfff4cddb, 0xffffffff, 0xff141018, 0xffff2d7a, 0xffff8fb8, 0xff9a8a93, 0, 0),
        make ("Midnight",  0xff0b0d14, 0xff171b2c, 0xff11141e, 0xffe8ecf5, 0xff00d1c1, 0xff6c5cff, 0xff5b6478, 1, 1),
        make ("Acid",      0xff0a0a0a, 0xff181e08, 0xff111111, 0xfff2f2f2, 0xffc6ff00, 0xff00ff88, 0xff5c6650, 2, 0),
        make ("Paper",     0xfff3ecdf, 0xffe5d8c2, 0xfffbf7ef, 0xff1b1b1b, 0xffe63b2e, 0xff1b1b1b, 0xff8c8170, 0, 1),
        make ("Sunset",    0xff1a0f1f, 0xff3a1430, 0xff22121f, 0xfffff1e6, 0xffff7a2f, 0xffffcf3f, 0xff8f6f7f, 1, 0),
        make ("Ice",       0xffeaf4ff, 0xffd2e5fa, 0xffffffff, 0xff0e1a2b, 0xff2f7bff, 0xff00c2ff, 0xff7d8ca3, 2, 1),
    };
    return looks;
}

Look Look::random (juce::Random& rng)
{
    using juce::Colour;
    const float h    = rng.nextFloat();
    const float h2   = std::fmod (h + 0.08f + rng.nextFloat() * 0.42f, 1.0f);
    const bool  dark = rng.nextBool();

    Look l;
    l.name    = "Custom";
    l.accent  = Colour::fromHSV (h,  0.75f + rng.nextFloat() * 0.25f, 1.0f,  1.0f);
    l.accent2 = Colour::fromHSV (h2, 0.55f + rng.nextFloat() * 0.35f, 1.0f,  1.0f);

    if (dark)
    {
        l.bg    = Colour::fromHSV (h, 0.45f, 0.07f, 1.0f);
        l.bg2   = Colour::fromHSV (h, 0.55f, 0.15f, 1.0f);
        l.card  = Colour::fromHSV (h, 0.35f, 0.10f, 1.0f);
        l.ink   = Colour::fromHSV (h, 0.05f, 0.96f, 1.0f);
        l.muted = Colour::fromHSV (h, 0.20f, 0.52f, 1.0f);
    }
    else
    {
        l.bg    = Colour::fromHSV (h, 0.10f, 0.97f, 1.0f);
        l.bg2   = Colour::fromHSV (h, 0.22f, 0.91f, 1.0f);
        l.card  = Colour::fromHSV (h, 0.03f, 1.00f, 1.0f);
        l.ink   = Colour::fromHSV (h, 0.40f, 0.09f, 1.0f);
        l.muted = Colour::fromHSV (h, 0.15f, 0.55f, 1.0f);
    }

    l.barStyle  = rng.nextInt (numBarStyles);
    l.ringStyle = rng.nextInt (numRingStyles);
    return l;
}

juce::ValueTree Look::toTree() const
{
    juce::ValueTree t (lookId);
    t.setProperty ("name", name, nullptr);
    t.setProperty ("bg", bg.toString(), nullptr);
    t.setProperty ("bg2", bg2.toString(), nullptr);
    t.setProperty ("card", card.toString(), nullptr);
    t.setProperty ("ink", ink.toString(), nullptr);
    t.setProperty ("accent", accent.toString(), nullptr);
    t.setProperty ("accent2", accent2.toString(), nullptr);
    t.setProperty ("muted", muted.toString(), nullptr);
    t.setProperty ("barStyle", barStyle, nullptr);
    t.setProperty ("ringStyle", ringStyle, nullptr);
    return t;
}

Look Look::fromTree (const juce::ValueTree& t, const Look& fallback)
{
    if (! t.isValid() || ! t.hasType (lookId))
        return fallback;

    auto colour = [&t] (const char* key, juce::Colour def)
    {
        return t.hasProperty (key) ? juce::Colour::fromString (t[key].toString()) : def;
    };

    Look l;
    l.name      = t.getProperty ("name", fallback.name).toString();
    l.bg        = colour ("bg", fallback.bg);
    l.bg2       = colour ("bg2", fallback.bg2);
    l.card      = colour ("card", fallback.card);
    l.ink       = colour ("ink", fallback.ink);
    l.accent    = colour ("accent", fallback.accent);
    l.accent2   = colour ("accent2", fallback.accent2);
    l.muted     = colour ("muted", fallback.muted);
    l.barStyle  = juce::jlimit (0, numBarStyles - 1,  (int) t.getProperty ("barStyle", fallback.barStyle));
    l.ringStyle = juce::jlimit (0, numRingStyles - 1, (int) t.getProperty ("ringStyle", fallback.ringStyle));
    return l;
}
