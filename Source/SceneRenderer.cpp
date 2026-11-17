#include "SceneRenderer.h"
#include <cmath>
#include <algorithm>

using namespace juce;

namespace
{
    struct Ctx
    {
        Graphics& g;
        const VisualEngine& e;
        const SceneInfo& info;
        const Look& L;
        float u;   // 1% of the canvas's shorter side; every size is a multiple of this
        float kick = 0.0f;   // drives the kick flashes; from the project's kick lane when loaded
    };

    Font boldFont (float height)    { return Font (FontOptions().withHeight (height).withStyle ("Bold")); }
    Font regularFont (float height) { return Font (FontOptions().withHeight (height)); }

    double effectivePpq (const Ctx& c)
    {
        // While FL is stopped, keep the grid moving at the project tempo.
        const auto& t = c.info.transport;
        return t.playing ? t.ppq : c.e.getTime() * t.bpm / 60.0;
    }

    int positiveMod (int a, int b) { return ((a % b) + b) % b; }

    // A "sticker" panel: hard offset shadow, outline, and a pill tag on the top edge.
    Rectangle<float> card (Ctx& c, Rectangle<float> r, const String& tag)
    {
        auto& g = c.g;
        const float u = c.u, radius = u * 1.4f;

        g.setColour (c.L.accent);
        g.fillRoundedRectangle (r.translated (u * 0.9f, u * 0.9f), radius);
        g.setColour (c.L.card);
        g.fillRoundedRectangle (r, radius);
        g.setColour (c.L.ink);
        g.drawRoundedRectangle (r, radius, u * 0.35f);

        if (tag.isNotEmpty())
        {
            const auto font = boldFont (u * 2.1f);
            const float w = GlyphArrangement::getStringWidth (font, tag) + u * 2.4f;
            const Rectangle<float> pill (r.getX() + u * 1.6f, r.getY() - u * 1.3f, w, u * 2.6f);

            g.setColour (c.L.ink);
            g.fillRoundedRectangle (pill, u * 0.6f);
            g.setColour (c.L.card);
            g.setFont (font);
            g.drawText (tag, pill, Justification::centred, false);
        }

        return r.reduced (u * 2.2f).withTrimmedTop (u * 0.8f);
    }

    void background (Ctx& c, Rectangle<float> canvas)
    {
        auto& g = c.g;
        g.setGradientFill (ColourGradient (c.L.bg, canvas.getTopLeft(), c.L.bg2, canvas.getBottomRight(), false));
        g.fillRect (canvas);

        // Dot texture.
        const float step = c.u * 7.0f, dot = c.u * 0.45f;
        g.setColour (c.L.muted.withAlpha (0.18f));
        for (float y = canvas.getY() + step * 0.5f; y < canvas.getBottom(); y += step)
            for (float x = canvas.getX() + step * 0.5f; x < canvas.getRight(); x += step)
                g.fillEllipse (x - dot * 0.5f, y - dot * 0.5f, dot, dot);

        // Whole-poster flash on the kick.
        g.setColour (c.L.accent.withAlpha (0.10f * c.kick));
        g.fillRect (canvas);
    }

    void header (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        const auto& t = c.info.transport;

        const float d = r.getHeight() * 0.5f * (1.0f + 0.4f * c.kick);
        g.setColour (t.playing ? c.L.accent : c.L.muted);
        g.fillEllipse (r.getX(), r.getCentreY() - d * 0.5f, d, d);

        g.setColour (c.L.ink);
        g.setFont (boldFont (r.getHeight() * 0.6f));
        g.drawText (t.playing ? "NOW PLAYING" : "STANDING BY", r.withTrimmedLeft (d + u * 1.5f), Justification::centredLeft, false);

        const double ppq = effectivePpq (c);
        const int bar  = (int) std::floor (ppq / t.beatsPerBar) + 1;
        const int beat = positiveMod ((int) std::floor (ppq), t.beatsPerBar) + 1;
        g.drawText (String (roundToInt (t.bpm)) + " BPM  /  " + String (bar) + "." + String (beat),
                    r, Justification::centredRight, false);
    }

    void titleBlock (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        const float kick = c.kick;

        auto titleArea  = r.removeFromTop (r.getHeight() * 0.68f);
        auto artistArea = r;

        const auto title = c.info.title.isNotEmpty() ? c.info.title.toUpperCase() : String ("UNTITLED");
        g.setFont (boldFont (titleArea.getHeight() * 0.9f * (1.0f + 0.03f * kick)));

        // Offset accent copy behind the title, nudged further on the kick.
        const float off = u * (0.5f + 0.9f * kick);
        g.setColour (c.L.accent);
        g.drawFittedText (title, titleArea.translated (off, off).toNearestInt(), Justification::bottomLeft, 1, 0.55f);
        g.setColour (c.L.ink);
        g.drawFittedText (title, titleArea.toNearestInt(), Justification::bottomLeft, 1, 0.55f);

        // Underline that stretches with loudness.
        const float level = jlimit (0.0f, 1.0f, jmap (c.e.getLevelDb(), c.info.floorDb, 0.0f, 0.0f, 1.0f));
        auto line = artistArea.removeFromTop (u * 1.2f).withWidth (artistArea.getWidth() * (0.15f + 0.6f * level));
        g.setColour (c.L.accent);
        g.fillRoundedRectangle (line, u * 0.6f);

        if (c.info.artist.isNotEmpty())
        {
            g.setColour (c.L.muted);
            g.setFont (regularFont (jmin (artistArea.getHeight() * 0.8f, u * 4.5f)));
            g.drawText (c.info.artist, artistArea, Justification::centredLeft, true);
        }
    }

    void spectrumModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        auto in = card (c, r, "SPECTRUM");

        const auto& levels = c.e.getSpectrum().getLevels();
        const auto& peaks  = c.e.getSpectrum().getPeaks();
        if (levels.empty())
            return;

        const float n    = (float) levels.size();
        const float slot = in.getWidth() / n;
        const float gap  = slot > u * 0.9f ? jmax (1.0f, slot * 0.22f) : 0.0f;
        const float barW = jmax (1.0f, slot - gap);
        const int   style = c.L.barStyle;

        if (style == 1)
        {
            // Mirrored around the centre line.
            const float mid = in.getCentreY(), half = in.getHeight() * 0.5f;
            g.setGradientFill (ColourGradient (c.L.accent, 0, mid, c.L.accent2, 0, in.getY(), false));
            for (size_t i = 0; i < levels.size(); ++i)
            {
                const float h = levels[i] * half;
                if (h < 0.5f) continue;
                g.fillRoundedRectangle (in.getX() + slot * (float) i + gap * 0.5f, mid - h, barW, h * 2.0f, jmin (u * 0.4f, barW * 0.4f));
            }
            g.setColour (c.L.ink.withAlpha (0.35f));
            g.drawHorizontalLine ((int) mid, in.getX(), in.getRight());
            return;
        }

        g.setGradientFill (ColourGradient (c.L.accent2, 0, in.getBottom(), c.L.accent, 0, in.getY(), false));

        if (style == 2)
        {
            // Stacked blocks.
            const float cell = jmax (2.0f, barW * 0.8f), cellGap = jmax (1.0f, cell * 0.3f);
            for (size_t i = 0; i < levels.size(); ++i)
            {
                const float h = levels[i] * in.getHeight();
                const float x = in.getX() + slot * (float) i + gap * 0.5f;
                for (float y = in.getBottom() - cell; y >= in.getBottom() - h; y -= cell + cellGap)
                    g.fillRect (x, y, barW, cell);
            }
        }
        else
        {
            for (size_t i = 0; i < levels.size(); ++i)
            {
                const float h = levels[i] * in.getHeight();
                if (h < 0.5f) continue;
                g.fillRoundedRectangle (in.getX() + slot * (float) i + gap * 0.5f, in.getBottom() - h, barW, h, jmin (u * 0.4f, barW * 0.4f));
            }
        }

        g.setColour (c.L.ink);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            if (peaks[i] <= 0.01f) continue;
            const float y = in.getBottom() - peaks[i] * in.getHeight();
            g.fillRect (in.getX() + slot * (float) i + gap * 0.5f, y - u * 0.25f, barW, jmax (1.5f, u * 0.4f));
        }
    }

    void audioLanesModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        const auto& t = c.info.transport;
        auto in = card (c, r, "TRACK");

        auto labels = in.removeFromLeft (u * 10.0f);
        in.removeFromLeft (u * 1.0f);

        const float laneH  = in.getHeight() / (float) VisualEngine::numLanes;
        const float hitX   = in.getRight() - in.getWidth() * 0.12f;
        const double beatLen = 60.0 / jmax (1.0, t.bpm);
        const double window  = jlimit (1.0, 12.0, beatLen * t.beatsPerBar * 2.0);   // two bars visible
        const float pxPerSec = (float) ((hitX - in.getX()) / window);

        {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (in.toNearestInt());

        // Lane stripes.
        for (int lane = 0; lane < VisualEngine::numLanes; ++lane)
        {
            if (lane % 2 == 0)
            {
                g.setColour (c.L.muted.withAlpha (0.10f));
                g.fillRect (in.getX(), in.getY() + laneH * (float) lane, in.getWidth(), laneH);
            }
        }

        // Beat and bar grid scrolling left from the hit line.
        const double ppq = effectivePpq (c);
        const double phase = ppq - std::floor (ppq);
        for (int n = 0; ; ++n)
        {
            const float x = hitX - (float) ((phase + n) * beatLen) * pxPerSec;
            if (x < in.getX()) break;
            const bool barLine = positiveMod ((int) std::floor (ppq) - n, t.beatsPerBar) == 0;
            g.setColour (c.L.ink.withAlpha (barLine ? 0.45f : 0.15f));
            g.fillRect (x - (barLine ? u * 0.2f : u * 0.1f), in.getY(), barLine ? u * 0.4f : u * 0.2f, in.getHeight());
        }

        // Notes.
        const double now = c.e.getTime();
        for (int lane = 0; lane < VisualEngine::numLanes; ++lane)
        {
            const float y = in.getY() + laneH * (float) lane;
            const auto colour = (lane % 2 == 0) ? c.L.accent : c.L.accent2;

            for (const auto& note : c.e.getNotes (lane))
            {
                const float x0 = hitX - (float) (now - note.start) * pxPerSec;
                const float x1 = hitX - (float) (now - note.end) * pxPerSec;
                if (x1 < in.getX()) continue;

                g.setColour (colour.withAlpha (0.45f + 0.55f * note.velocity));
                g.fillRoundedRectangle (x0, y + laneH * 0.2f, jmax (u * 1.0f, x1 - x0), laneH * 0.6f, jmin (u * 0.6f, laneH * 0.2f));
            }

            // Hit marker that flashes on each hit.
            const float pulse = c.e.getLanePulse (lane);
            const float s = laneH * (0.35f + 0.35f * pulse);
            g.setColour (colour.withAlpha (0.35f + 0.65f * pulse));
            g.fillRoundedRectangle (hitX - s * 0.5f, y + (laneH - s) * 0.5f, s, s, s * 0.25f);
        }

        g.setColour (c.L.ink);
        g.fillRect (hitX - u * 0.2f, in.getY(), u * 0.4f, in.getHeight());

        }   // end of clipped lane area

        // Lane labels, outside the clip region.
        g.setFont (boldFont (jmin (laneH * 0.45f, u * 2.4f)));
        for (int lane = 0; lane < VisualEngine::numLanes; ++lane)
        {
            const float pulse = c.e.getLanePulse (lane);
            g.setColour (c.L.ink.interpolatedWith (c.L.accent, pulse));
            g.drawText (VisualEngine::laneName (lane),
                        labels.withY (in.getY() + laneH * (float) lane).withHeight (laneH),
                        Justification::centredLeft, false);
        }
    }

    // ---- FL project lanes ----------------------------------------------------

    constexpr double flashSeconds = 0.15;

    // Host position mapped onto the project timeline (wrapped when the pattern loops).
    double timelinePpq (const Ctx& c)
    {
        const auto& tl = *c.info.timeline;
        const double ppq = c.info.transport.ppq;
        return tl.looping && tl.loopLength > 0.0 ? ppq - std::floor (ppq / tl.loopLength) * tl.loopLength : ppq;
    }

    // Seconds since the most recent note in `lane` started (huge if none yet).
    double secondsSinceLastHit (const FlpTimeline& tl, const FlpTimeline::Lane& lane, double ppq, double bpm)
    {
        auto it = std::upper_bound (lane.notes.begin(), lane.notes.end(), ppq,
                                    [] (double p, const FlpTimeline::Note& n) { return p < n.start; });
        double q = 1.0e9;
        if (it != lane.notes.begin())
            q = ppq - std::prev (it)->start;
        else if (tl.looping && ! lane.notes.empty())
            q = ppq + tl.loopLength - lane.notes.back().start;   // last note of the previous pass
        return q * 60.0 / jmax (1.0, bpm);
    }

    float lanePulse (const Ctx& c, const FlpTimeline::Lane& lane)
    {
        if (! c.info.transport.playing)
            return 0.0f;
        const double s = secondsSinceLastHit (*c.info.timeline, lane, timelinePpq (c), c.info.transport.bpm);
        return (float) std::exp (-s / flashSeconds);
    }

    float projectKick (const Ctx& c)
    {
        for (const auto& lane : c.info.timeline->lanes)
            if (lane.name.containsIgnoreCase ("kick"))
                return lanePulse (c, lane);
        return c.e.getKickPulse();
    }

    void projectLanesModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        const auto& t  = c.info.transport;
        const auto& tl = *c.info.timeline;
        auto in = card (c, r, "TRACKS");

        const int numLanes = (int) tl.lanes.size();
        const float laneH  = in.getHeight() / (float) numLanes;

        auto labels = in.removeFromLeft (jmin (u * 16.0f, in.getWidth() * 0.28f));
        in.removeFromLeft (u * 1.0f);

        // Two bars behind the hit line, one bar ahead of it.
        const double barQ   = (double) t.beatsPerBar;
        const float  hitX   = in.getX() + in.getWidth() * 0.66f;
        const float  pxPerQ = (float) ((hitX - in.getX()) / (barQ * 2.0));
        const double now    = timelinePpq (c);
        const double fromQ  = now - (hitX - in.getX()) / pxPerQ;
        const double toQ    = now + (in.getRight() - hitX) / pxPerQ;

        {
            Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (in.toNearestInt());

            for (int lane = 0; lane < numLanes; lane += 2)
            {
                g.setColour (c.L.muted.withAlpha (0.10f));
                g.fillRect (in.getX(), in.getY() + laneH * (float) lane, in.getWidth(), laneH);
            }

            // Grid on whole beats; bar lines thicker.
            for (double q = std::ceil (fromQ); q <= toQ; q += 1.0)
            {
                const float x = hitX + (float) (q - now) * pxPerQ;
                const bool barLine = positiveMod ((int) q, t.beatsPerBar) == 0;
                g.setColour (c.L.ink.withAlpha (barLine ? 0.45f : 0.15f));
                g.fillRect (x - (barLine ? u * 0.2f : u * 0.1f), in.getY(), barLine ? u * 0.4f : u * 0.2f, in.getHeight());
            }

            // A looping pattern repeats, so also draw the passes either side of this one.
            const int copies = tl.looping ? 1 : 0;

            for (int lane = 0; lane < numLanes; ++lane)
            {
                const auto& L = tl.lanes[(size_t) lane];
                const float y = in.getY() + laneH * (float) lane;
                const auto colour = (lane % 2 == 0) ? c.L.accent : c.L.accent2;
                const float noteH = laneH * 0.6f, radius = jmin (u * 0.6f, laneH * 0.2f);

                for (int k = -copies; k <= copies; ++k)
                {
                    const double shift = k * tl.loopLength;
                    auto first = std::lower_bound (L.notes.begin(), L.notes.end(), fromQ - shift - 8.0,
                                                   [] (const FlpTimeline::Note& n, double q) { return n.start < q; });

                    for (auto it = first; it != L.notes.end() && it->start + shift <= toQ; ++it)
                    {
                        const double start = it->start + shift;
                        const float x0 = hitX + (float) (start - now) * pxPerQ;
                        const float w  = jmax (u * 1.0f, (float) jmin (it->length, 1.0) * pxPerQ);
                        if (x0 + w < in.getX()) continue;

                        const Rectangle<float> box (x0, y + (laneH - noteH) * 0.5f, w, noteH);
                        if (start <= now)
                        {
                            g.setColour (colour.withAlpha (0.45f + 0.55f * it->velocity));
                            g.fillRoundedRectangle (box, radius);
                        }
                        else
                        {
                            // Upcoming notes are outlined so they read as "about to hit".
                            g.setColour (colour.withAlpha (0.22f));
                            g.fillRoundedRectangle (box, radius);
                            g.setColour (colour);
                            g.drawRoundedRectangle (box, radius, jmax (1.0f, u * 0.25f));
                        }
                    }
                }

                const float pulse = lanePulse (c, L);
                const float s = laneH * (0.35f + 0.35f * pulse);
                g.setColour (colour.withAlpha (0.35f + 0.65f * pulse));
                g.fillRoundedRectangle (hitX - s * 0.5f, y + (laneH - s) * 0.5f, s, s, s * 0.25f);
            }

            g.setColour (c.L.ink);
            g.fillRect (hitX - u * 0.2f, in.getY(), u * 0.4f, in.getHeight());
        }

        g.setFont (boldFont (jmin (laneH * 0.42f, u * 2.4f)));
        for (int lane = 0; lane < numLanes; ++lane)
        {
            const auto& L = tl.lanes[(size_t) lane];
            g.setColour (c.L.ink.interpolatedWith (c.L.accent, lanePulse (c, L)));
            g.drawFittedText (L.name.toUpperCase(),
                              labels.withY (in.getY() + laneH * (float) lane).withHeight (laneH).toNearestInt(),
                              Justification::centredLeft, 1, 0.7f);
        }
    }

    void lanesModule (Ctx& c, Rectangle<float> r)
    {
        if (c.info.timeline != nullptr && ! c.info.timeline->isEmpty())
            projectLanesModule (c, r);
        else
            audioLanesModule (c, r);
    }


    void waveformModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        auto in = card (c, r, "WAVE");

        const auto& wave = c.e.getWaveform();
        const float col  = in.getWidth() / (float) c.e.getWaveformCapacity();
        const float mid  = in.getCentreY();
        const float half = in.getHeight() * 0.5f;
        const size_t n   = wave.size();

        for (size_t i = 0; i < n; ++i)
        {
            const float age = (float) (n - i) / (float) c.e.getWaveformCapacity();   // 0 newest .. 1 oldest
            const float h = jmax (c.u * 0.15f, std::sqrt (wave[i]) * half);
            const float x = in.getRight() - (float) (n - i) * col;
            g.setColour (c.L.accent.interpolatedWith (c.L.accent2, age).withAlpha (1.0f - 0.6f * age));
            g.fillRect (x, mid - h, jmax (1.0f, col * 0.7f), h * 2.0f);
        }
    }

    void ringModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        auto in = card (c, r, "SCOPE");

        const auto centre = in.getCentre();
        const float R = jmin (in.getWidth(), in.getHeight()) * 0.30f;
        const float kick = c.kick;

        g.setColour (c.L.accent2.withAlpha (0.25f + 0.5f * kick));
        const float core = R * (0.55f + 0.15f * kick);
        g.fillEllipse (Rectangle<float> (core * 2.0f, core * 2.0f).withCentre (centre));

        g.setColour (c.L.ink.withAlpha (0.25f));
        g.drawEllipse (Rectangle<float> (R * 2.7f, R * 2.7f).withCentre (centre), u * 0.25f);

        if (c.L.ringStyle == 1)
        {
            // Spectrum burst: one spoke per bar.
            const auto& levels = c.e.getSpectrum().getLevels();
            const size_t n = levels.size();
            g.setColour (c.L.accent);
            for (size_t i = 0; i < n; ++i)
            {
                const float a  = MathConstants<float>::twoPi * (float) i / (float) n - MathConstants<float>::halfPi;
                const float r0 = R * 0.8f, r1 = r0 + R * 0.75f * levels[i];
                g.drawLine (centre.x + r0 * std::cos (a), centre.y + r0 * std::sin (a),
                            centre.x + r1 * std::cos (a), centre.y + r1 * std::sin (a),
                            jmax (1.0f, u * 0.5f));
            }
            return;
        }

        // Oscilloscope wrapped around a circle.
        const auto& hist = c.e.getSpectrum().getHistory();
        constexpr int points = 256, span = 1024;
        const int start = (int) hist.size() - span;

        Path p;
        for (int i = 0; i < points; ++i)
        {
            const float s = hist[(size_t) (start + i * span / points)];
            const float a = MathConstants<float>::twoPi * (float) i / (float) points - MathConstants<float>::halfPi;
            const float rad = R * (1.0f + 0.5f * jlimit (-1.0f, 1.0f, s * 1.5f));
            const Point<float> pt (centre.x + rad * std::cos (a), centre.y + rad * std::sin (a));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        p.closeSubPath();
        g.setColour (c.L.accent);
        g.strokePath (p, PathStrokeType (jmax (1.0f, u * 0.5f), PathStrokeType::curved, PathStrokeType::rounded));
    }

    void beatModule (Ctx& c, Rectangle<float> r)
    {
        auto& g = c.g;
        const float u = c.u;
        const auto& t = c.info.transport;
        auto in = card (c, r, "BEAT");

        const double ppq = effectivePpq (c);
        const int beats = jlimit (1, 16, t.beatsPerBar);
        const int bar   = (int) std::floor (ppq / beats) + 1;
        const int beat  = positiveMod ((int) std::floor (ppq), beats);
        const float beatFrac = (float) (ppq - std::floor (ppq));

        auto top = in.removeFromTop (in.getHeight() * 0.5f);
        g.setColour (c.L.ink);
        g.setFont (boldFont (top.getHeight() * 0.8f));
        g.drawFittedText (String (bar).paddedLeft ('0', 3), top.toNearestInt(), Justification::centredLeft, 1, 0.6f);

        // One dot per beat; the current beat is filled and swells on the downbeat.
        auto dots = in.removeFromTop (in.getHeight() * 0.55f);
        const float slot = dots.getWidth() / (float) beats;
        const float d = jmin (slot * 0.7f, dots.getHeight() * 0.8f);
        for (int i = 0; i < beats; ++i)
        {
            const auto centre = Point<float> (dots.getX() + slot * ((float) i + 0.5f), dots.getCentreY());
            const bool current = i == beat;
            const float size = current ? d * (1.0f + 0.25f * (1.0f - beatFrac)) : d * 0.7f;
            auto circle = Rectangle<float> (size, size).withCentre (centre);
            if (current) { g.setColour (c.L.accent); g.fillEllipse (circle); }
            else         { g.setColour (c.L.ink.withAlpha (0.35f)); g.drawEllipse (circle, u * 0.3f); }
        }

        // Level meter.
        auto meter = in.reduced (0, in.getHeight() * 0.25f);
        const float level = jlimit (0.0f, 1.0f, jmap (c.e.getLevelDb(), c.info.floorDb, 0.0f, 0.0f, 1.0f));
        g.setColour (c.L.muted.withAlpha (0.25f));
        g.fillRoundedRectangle (meter, meter.getHeight() * 0.5f);
        g.setGradientFill (ColourGradient (c.L.accent2, meter.getX(), 0, c.L.accent, meter.getRight(), 0, false));
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * level), meter.getHeight() * 0.5f);
    }
}

void SceneRenderer::draw (Graphics& g, Rectangle<float> canvas, const VisualEngine& engine, const SceneInfo& info)
{
    Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (canvas.toNearestInt());

    Ctx c { g, engine, info, info.look, jmin (canvas.getWidth(), canvas.getHeight()) / 100.0f };
    c.kick = (info.timeline != nullptr && ! info.timeline->isEmpty()) ? projectKick (c) : engine.getKickPulse();
    const float u = c.u;
    const float gap = u * 4.5f;

    background (c, canvas);
    auto area = canvas.reduced (u * 6.0f);

    if (canvas.getWidth() / canvas.getHeight() > 1.25f)
    {
        // Landscape: identity column on the left, analysis column on the right.
        auto left = area.removeFromLeft (area.getWidth() * 0.38f);
        area.removeFromLeft (gap);

        header (c, left.removeFromTop (u * 4.5f));
        left.removeFromTop (u * 2.0f);
        titleBlock (c, left.removeFromTop (left.getHeight() * 0.30f));
        left.removeFromTop (gap);
        ringModule (c, left.removeFromTop (left.getHeight() * 0.62f));
        left.removeFromTop (gap);
        beatModule (c, left);

        area.removeFromTop (u * 1.5f);
        const float h = area.getHeight() - gap * 2.0f;
        spectrumModule (c, area.removeFromTop (h * 0.42f));
        area.removeFromTop (gap);
        lanesModule (c, area.removeFromTop (h * 0.36f));
        area.removeFromTop (gap);
        waveformModule (c, area);
    }
    else
    {
        // Portrait / square: one stacked column.
        header (c, area.removeFromTop (u * 4.5f));
        area.removeFromTop (u * 2.0f);
        titleBlock (c, area.removeFromTop (area.getHeight() * 0.15f));
        area.removeFromTop (gap);

        const float h = area.getHeight() - gap * 3.0f;
        spectrumModule (c, area.removeFromTop (h * 0.30f));
        area.removeFromTop (gap);
        lanesModule (c, area.removeFromTop (h * 0.28f));
        area.removeFromTop (gap);
        waveformModule (c, area.removeFromTop (h * 0.13f));
        area.removeFromTop (gap);

        auto ring = area.removeFromLeft (area.getWidth() * 0.55f);
        area.removeFromLeft (gap);
        ringModule (c, ring);
        beatModule (c, area);
    }
}
