#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "VideoExporter.h"

BeatVizProcessor::BeatVizProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "BeatVizState", createLayout())
{
}

BeatVizProcessor::~BeatVizProcessor()
{
    exporter.reset();   // stops the render thread before anything else goes away
}

juce::AudioProcessorValueTreeState::ParameterLayout BeatVizProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamIDs::bars, 1 },
                                                     "Bars", 16, 128, 64));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::release, 1 }, "Release",
                                                       NormalisableRange<float> (30.0f, 2000.0f, 1.0f, 0.4f), 350.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms")));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::floorDb, 1 }, "Floor",
                                                       NormalisableRange<float> (-120.0f, -30.0f, 1.0f), -78.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::tilt, 1 }, "Tilt",
                                                       NormalisableRange<float> (0.0f, 6.0f, 0.1f), 3.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB/oct")));
    return layout;
}

void BeatVizProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);
}

bool BeatVizProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out;
}

TransportInfo BeatVizProcessor::getTransport() const noexcept
{
    TransportInfo t;
    t.bpm         = hostBpm.load();
    t.ppq         = hostPpq.load();
    t.playing     = hostPlaying.load();
    t.beatsPerBar = hostBeatsPerBar.load();
    return t;
}

void BeatVizProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    bool playing = false, hasPosition = false;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            hasPosition = true;
            playing = pos->getIsPlaying();
            hostPlaying.store (playing);
            if (auto bpm = pos->getBpm())         hostBpm.store (*bpm);
            if (auto ppq = pos->getPpqPosition()) hostPpq.store (*ppq);
            if (auto sig = pos->getTimeSignature())
            {
                hostBeatsPerBar.store (juce::jmax (1, sig->numerator));
                hostDenominator.store (juce::jmax (1, sig->denominator));
            }
        }
    }

    if (numIn == 0)
        return;

    captureForRecording (buffer, playing, hasPosition);

    // Mix down to mono in fixed-size chunks so nothing is allocated on the audio thread.
    constexpr int chunk = 512;
    float mono[chunk];
    const float scale = 1.0f / (float) numIn;

    for (int offset = 0; offset < buffer.getNumSamples(); offset += chunk)
    {
        const int n = juce::jmin (chunk, buffer.getNumSamples() - offset);

        juce::FloatVectorOperations::copyWithMultiply (mono, buffer.getReadPointer (0, offset), scale, n);
        for (int ch = 1; ch < numIn; ++ch)
            juce::FloatVectorOperations::addWithMultiply (mono, buffer.getReadPointer (ch, offset), scale, n);

        fifo.push (mono, n);
    }
}

void BeatVizProcessor::captureForRecording (const juce::AudioBuffer<float>& buffer, bool playing, bool hasPosition)
{
    auto state = (RecState) recState.load();

    // The standalone app has no transport, so it starts straight away.
    if (state == RecState::armed && (playing || ! hasPosition))
    {
        const double bpm = hostBpm.load();
        const double quartersPerBar = hostBeatsPerBar.load() * 4.0 / hostDenominator.load();
        const double seconds = recBars.load() * quartersPerBar * 60.0 / juce::jmax (1.0, bpm);

        recStart.bpm         = bpm;
        recStart.ppq         = hostPpq.load();
        recStart.playing     = true;
        recStart.beatsPerBar = hostBeatsPerBar.load();

        recTarget.store (juce::jlimit (1, recBuffer.getNumSamples(), (int) (seconds * getSampleRate())));
        recWritten.store (0);
        recState.store ((int) RecState::recording);
        state = RecState::recording;
    }

    if (state != RecState::recording)
        return;

    if (hasPosition && ! playing)
    {
        recState.store ((int) RecState::done);   // FL stopped before the bars ran out: keep what we have
        return;
    }

    const int written = recWritten.load();
    const int n = juce::jmin (buffer.getNumSamples(), recTarget.load() - written);

    if (n > 0)
        for (int ch = 0; ch < recBuffer.getNumChannels(); ++ch)
            recBuffer.copyFrom (ch, written, buffer, juce::jmin (ch, buffer.getNumChannels() - 1), 0, n);

    recWritten.store (written + n);
    if (written + n >= recTarget.load())
        recState.store ((int) RecState::done);
}

void BeatVizProcessor::armRecording (int bars)
{
    const auto state = getRecState();
    if (state == RecState::recording || state == RecState::armed)
        return;

    // Size the buffer for the requested length at the current tempo, with room for a
    // slower tempo at the start point. Allocation happens here, never on the audio thread.
    const double sr  = juce::jmax (8000.0, getSampleRate());
    const double bpm = juce::jmax (40.0, hostBpm.load());
    const double quartersPerBar = hostBeatsPerBar.load() * 4.0 / hostDenominator.load();
    const double seconds = juce::jlimit (5.0, 600.0, bars * quartersPerBar * 60.0 / bpm * 1.5 + 2.0);

    recBuffer.setSize (2, (int) (seconds * sr), false, true, false);
    recBars.store (bars);
    recWritten.store (0);
    recState.store ((int) RecState::armed);
}

void BeatVizProcessor::cancelRecording()
{
    if (getRecState() == RecState::armed)
        recState.store ((int) RecState::idle);
}

void BeatVizProcessor::stopRecordingEarly()
{
    int expected = (int) RecState::recording;
    recState.compare_exchange_strong (expected, (int) RecState::done);
}

float BeatVizProcessor::getRecProgress() const noexcept
{
    return (float) recWritten.load() / (float) juce::jmax (1, recTarget.load());
}

BeatVizProcessor::Recording BeatVizProcessor::takeRecording()
{
    Recording r;
    if (getRecState() != RecState::done)
        return r;

    const int n = recWritten.load();
    r.audio.setSize (recBuffer.getNumChannels(), n);
    for (int ch = 0; ch < recBuffer.getNumChannels(); ++ch)
        r.audio.copyFrom (ch, 0, recBuffer, ch, 0, n);

    r.sampleRate = getSampleRate();
    r.start = recStart;

    recState.store ((int) RecState::idle);
    return r;
}

void BeatVizProcessor::startExport (std::unique_ptr<VideoExporter> job)
{
    exporter = std::move (job);
    exporter->startThread();
}

juce::AudioProcessorEditor* BeatVizProcessor::createEditor()
{
    return new BeatVizEditor (*this);
}

void BeatVizProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = params.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void BeatVizProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (params.state.getType()))
            params.replaceState (juce::ValueTree::fromXml (*xml));

    // Bring back the FL project the lanes were following, if it's still there.
    if (auto f = getProjectFile(); f.existsAsFile())
        loadProject (f);
    else
        timeline.reset();
}

namespace { const juce::Identifier projectPathId ("flpPath"); }

juce::File BeatVizProcessor::getProjectFile() const
{
    const auto path = params.state.getProperty (projectPathId).toString();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

juce::Result BeatVizProcessor::loadProject (const juce::File& file)
{
    auto loaded = std::make_shared<FlpTimeline>();
    auto result = FlpTimeline::load (file, *loaded);
    if (result.failed())
        return result;

    timeline = std::move (loaded);
    timelineFileTime = file.getLastModificationTime();
    params.state.setProperty (projectPathId, file.getFullPathName(), nullptr);
    return result;
}

void BeatVizProcessor::clearProject()
{
    timeline.reset();
    params.state.removeProperty (projectPathId, nullptr);
}

void BeatVizProcessor::reloadProjectIfChanged()
{
    // Re-read after every Ctrl+S in FL so the lanes follow pattern edits.
    const auto f = getProjectFile();
    if (timeline != nullptr && f.existsAsFile() && f.getLastModificationTime() != timelineFileTime)
        loadProject (f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BeatVizProcessor();
}
