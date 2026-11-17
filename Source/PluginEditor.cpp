#include "PluginEditor.h"
#include "SceneRenderer.h"
#include "VideoExporter.h"

namespace
{
    namespace UI
    {
        const juce::Colour panel   { 0xff12141b };
        const juce::Colour field   { 0xff1c1f29 };
        const juce::Colour text    { 0xffe8ecf5 };
        const juce::Colour dim     { 0xff7a8296 };
        const juce::Colour rec     { 0xffff2d55 };
        const juce::Colour accent  { 0xff6c5cff };
    }

    const juce::Identifier titleId ("title"), artistId ("artist"), aspectId ("aspect"),
                           recBarsId ("recBars"), themeId ("theme"), lookId ("look");

    const int recBarChoices[] = { 1, 2, 4, 8, 16, 32 };
    constexpr int customThemeId = 99;
}

BeatVizEditor::BeatVizEditor (BeatVizProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pullBuffer (8192)
{
    engine.setFrameRate (60.0);

    // Look: restore from state, else the first built-in.
    const auto& looks = Look::builtIns();
    look = Look::fromTree (proc.params.state.getChildWithName (lookId), looks.front());

    setUpTextField (titleEdit,  titleId.toString(),  "Track title");
    setUpTextField (artistEdit, artistId.toString(), "Artist");

    for (int i = 0; i < (int) looks.size(); ++i)
        themeBox.addItem (looks[(size_t) i].name, i + 1);
    themeBox.addItem ("Custom", customThemeId);
    themeBox.setItemEnabled (customThemeId, false);
    themeBox.setSelectedId ((int) getProp (themeId, 1), juce::dontSendNotification);
    themeBox.onChange = [this]
    {
        const int id = themeBox.getSelectedId();
        if (id >= 1 && id <= (int) Look::builtIns().size())
        {
            setProp (themeId, id);
            applyLook (Look::builtIns()[(size_t) id - 1]);
        }
    };
    addAndMakeVisible (themeBox);

    randomButton.onClick = [this]
    {
        setProp (themeId, customThemeId);
        themeBox.setSelectedId (customThemeId, juce::dontSendNotification);
        applyLook (Look::random (rng));
    };
    addAndMakeVisible (randomButton);

    const auto& aspects = aspectPresets();
    for (int i = 0; i < (int) aspects.size(); ++i)
        aspectBox.addItem (juce::String (aspects[(size_t) i].label) + "  ("
                               + juce::String (aspects[(size_t) i].width) + "x" + juce::String (aspects[(size_t) i].height) + ")",
                           i + 1);
    aspectBox.setSelectedId ((int) getProp (aspectId, 0) + 1, juce::dontSendNotification);
    aspectBox.onChange = [this] { setProp (aspectId, aspectBox.getSelectedId() - 1); repaint(); };
    addAndMakeVisible (aspectBox);

    for (int bars : recBarChoices)
        recBarsBox.addItem (juce::String (bars) + (bars == 1 ? " bar" : " bars"), bars);
    recBarsBox.setSelectedId ((int) getProp (recBarsId, 8), juce::dontSendNotification);
    recBarsBox.onChange = [this] { setProp (recBarsId, recBarsBox.getSelectedId()); };
    addAndMakeVisible (recBarsBox);

    recButton.setColour (juce::TextButton::buttonColourId, UI::rec);
    recButton.onClick = [this] { onRecClicked(); };
    addAndMakeVisible (recButton);

    showButton.onClick = [this] { if (lastExport.existsAsFile()) lastExport.revealToUser(); };
    showButton.setEnabled (false);
    addAndMakeVisible (showButton);

    status.setColour (juce::Label::textColourId, UI::dim);
    status.setFont (juce::Font (juce::FontOptions (13.0f)));
    addAndMakeVisible (status);

    projectButton.onClick = [this]
    {
        auto start = proc.getProjectFile();
        if (! start.existsAsFile())
            start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Image-Line/FL Studio/Projects");

        chooser = std::make_unique<juce::FileChooser> ("Pick the FL Studio project this beat is from", start, "*.flp");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (auto f = fc.getResult(); f.existsAsFile())
                                      openProject (f);
                              });
    };
    addAndMakeVisible (projectButton);

    clearProjectButton.onClick = [this] { proc.clearProject(); updateProjectUi(); repaint(); };
    addAndMakeVisible (clearProjectButton);

    projectLabel.setColour (juce::Label::textColourId, UI::dim);
    projectLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    addAndMakeVisible (projectLabel);
    updateProjectUi();

    setUpSlider (barsSlider,    ParamIDs::bars,    "Bars");
    setUpSlider (releaseSlider, ParamIDs::release, "Release");
    setUpSlider (floorSlider,   ParamIDs::floorDb, "Floor");
    setUpSlider (tiltSlider,    ParamIDs::tilt,    "Tilt");

    for (auto* box : { &themeBox, &aspectBox, &recBarsBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, UI::field);
        box->setColour (juce::ComboBox::textColourId, UI::text);
        box->setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    }

    setResizable (true, true);
    setResizeLimits (640, 560, 2600, 1800);
    setSize (980, 800);

    updateRecordingUi();
    lastFrameMs = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);
}

BeatVizEditor::~BeatVizEditor()
{
    stopTimer();
}

//==============================================================================
juce::var BeatVizEditor::getProp (const juce::Identifier& id, const juce::var& fallback) const
{
    return proc.params.state.getProperty (id, fallback);
}

void BeatVizEditor::setProp (const juce::Identifier& id, const juce::var& value)
{
    proc.params.state.setProperty (id, value, nullptr);
}

void BeatVizEditor::applyLook (const Look& newLook)
{
    look = newLook;
    auto state = proc.params.state;
    state.removeChild (state.getChildWithName (lookId), nullptr);
    state.appendChild (look.toTree(), nullptr);
    repaint();
}

void BeatVizEditor::setUpTextField (juce::TextEditor& editor, const juce::String& prop, const juce::String& placeholder)
{
    editor.setText (getProp (juce::Identifier (prop), {}).toString(), false);
    editor.setTextToShowWhenEmpty (placeholder, UI::dim);
    editor.setColour (juce::TextEditor::backgroundColourId, UI::field);
    editor.setColour (juce::TextEditor::textColourId, UI::text);
    editor.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    editor.setFont (juce::Font (juce::FontOptions (14.0f)));
    editor.setIndents (8, 7);
    editor.onTextChange = [this, &editor, prop] { setProp (juce::Identifier (prop), editor.getText()); };
    addAndMakeVisible (editor);
}

void BeatVizEditor::setUpSlider (LabelledSlider& s, const juce::String& paramId, const juce::String& name)
{
    s.slider.setSliderStyle (juce::Slider::LinearHorizontal);
    s.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
    s.slider.setColour (juce::Slider::thumbColourId,          UI::accent);
    s.slider.setColour (juce::Slider::trackColourId,          UI::accent.withAlpha (0.5f));
    s.slider.setColour (juce::Slider::backgroundColourId,     UI::field);
    s.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.slider.setColour (juce::Slider::textBoxTextColourId,    UI::text);

    s.label.setText (name, juce::dontSendNotification);
    s.label.setColour (juce::Label::textColourId, UI::dim);

    s.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, paramId, s.slider);

    addAndMakeVisible (s.slider);
    addAndMakeVisible (s.label);
}

//==============================================================================
juce::Rectangle<int> BeatVizEditor::canvasBounds() const
{
    const auto& preset = aspectPresets()[(size_t) juce::jlimit (0, 3, (int) getProp (aspectId, 0))];
    const float aspect = (float) preset.width / (float) preset.height;

    auto area = previewArea.toFloat().reduced (12.0f);
    float w = area.getWidth(), h = w / aspect;
    if (h > area.getHeight()) { h = area.getHeight(); w = h * aspect; }

    return juce::Rectangle<float> (w, h).withCentre (area.getCentre()).toNearestInt();
}

void BeatVizEditor::paint (juce::Graphics& g)
{
    g.fillAll (UI::panel);

    SceneInfo info;
    info.look      = look;
    info.title     = titleEdit.getText();
    info.artist    = artistEdit.getText();
    info.transport = proc.getTransport();
    info.floorDb   = proc.params.getRawParameterValue (ParamIDs::floorDb)->load();
    info.timeline  = proc.getTimeline();

    const auto canvas = canvasBounds();
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRect (canvas.translated (0, 4).expanded (2));
    SceneRenderer::draw (g, canvas.toFloat(), engine, info);
}

void BeatVizEditor::resized()
{
    auto area = getLocalBounds();

    auto row1 = area.removeFromTop (46).reduced (10, 8);
    titleEdit.setBounds (row1.removeFromLeft (row1.getWidth() * 34 / 100));
    row1.removeFromLeft (8);
    artistEdit.setBounds (row1.removeFromLeft (row1.getWidth() * 40 / 100));
    row1.removeFromLeft (8);
    randomButton.setBounds (row1.removeFromRight (100));
    row1.removeFromRight (8);
    themeBox.setBounds (row1);

    auto row2 = area.removeFromTop (38).reduced (10, 0).withTrimmedBottom (8);
    aspectBox.setBounds (row2.removeFromLeft (170));
    row2.removeFromLeft (8);
    recBarsBox.setBounds (row2.removeFromLeft (100));
    row2.removeFromLeft (8);
    recButton.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (8);
    showButton.setBounds (row2.removeFromRight (90));
    row2.removeFromRight (8);
    status.setBounds (row2);

    auto row3 = area.removeFromTop (34).reduced (10, 0).withTrimmedBottom (6);
    projectButton.setBounds (row3.removeFromLeft (170));
    row3.removeFromLeft (8);
    clearProjectButton.setBounds (row3.removeFromLeft (100));
    row3.removeFromLeft (8);
    projectLabel.setBounds (row3);

    auto controls = area.removeFromBottom (44).reduced (10, 8);
    previewArea = area;

    LabelledSlider* sliders[] = { &barsSlider, &releaseSlider, &floorSlider, &tiltSlider };
    const int cell = controls.getWidth() / 4;
    for (auto* s : sliders)
    {
        auto c = controls.removeFromLeft (cell).reduced (4, 0);
        s->label.setBounds (c.removeFromLeft (56));
        s->slider.setBounds (c);
    }
}

//==============================================================================
SpectrumAnalyzer::Settings BeatVizEditor::currentAnalysisSettings() const
{
    auto& p = proc.params;
    SpectrumAnalyzer::Settings s;
    s.numBars    = (int) p.getRawParameterValue (ParamIDs::bars)->load();
    s.releaseMs  = p.getRawParameterValue (ParamIDs::release)->load();
    s.floorDb    = p.getRawParameterValue (ParamIDs::floorDb)->load();
    s.tiltDbOct  = p.getRawParameterValue (ParamIDs::tilt)->load();
    s.sampleRate = proc.getCurrentSampleRate();
    return s;
}

void BeatVizEditor::onRecClicked()
{
    using RS = BeatVizProcessor::RecState;

    if (auto* ex = proc.getExporter(); ex != nullptr && ! ex->isFinished())
        return;   // one export at a time

    switch (proc.getRecState())
    {
        case RS::armed:     proc.cancelRecording(); break;
        case RS::recording: proc.stopRecordingEarly(); break;
        case RS::done:      break;
        case RS::idle:
            ffmpegMissing = VideoExporter::findFfmpeg() == juce::File();
            if (ffmpegMissing)
                break;
            proc.armRecording (recBarsBox.getSelectedId());
            break;
    }
    updateRecordingUi();
}

void BeatVizEditor::updateRecordingUi()
{
    using RS = BeatVizProcessor::RecState;

    auto* ex = proc.getExporter();
    const bool exporting = ex != nullptr && ! ex->isFinished();
    const auto state = proc.getRecState();

    // A finished take: hand it to the exporter.
    if (state == RS::done && ! exporting)
    {
        auto take = proc.takeRecording();

        VideoExporter::Job job;
        job.sampleRate = take.sampleRate;
        job.audio      = std::move (take.audio);
        job.analysis   = currentAnalysisSettings();
        job.scene.look    = look;
        job.scene.title   = titleEdit.getText();
        job.scene.artist  = artistEdit.getText();
        job.scene.floorDb = job.analysis.floorDb;
        job.scene.transport = take.start;
        job.scene.timeline  = proc.getTimeline();

        const auto& preset = aspectPresets()[(size_t) juce::jlimit (0, 3, (int) getProp (aspectId, 0))];
        job.width  = preset.width;
        job.height = preset.height;
        job.fps    = 30;
        job.ffmpeg = VideoExporter::findFfmpeg();
        job.output = VideoExporter::defaultOutputFile (job.scene.title);

        proc.startExport (std::make_unique<VideoExporter> (std::move (job)));
        ex = proc.getExporter();
    }

    juce::String text, button = "REC";
    auto colour = UI::dim;

    if (ex != nullptr && ! ex->isFinished())
    {
        text = "Rendering video... " + juce::String (juce::roundToInt (ex->getProgress() * 100.0f)) + "%";
        colour = UI::text;
    }
    else switch (proc.getRecState())
    {
        case RS::armed:
            text = "Armed: press play in FL. Records " + recBarsBox.getText() + ".";
            button = "Cancel";
            colour = UI::rec;
            break;
        case RS::recording:
            text = "Recording... " + juce::String (juce::roundToInt (proc.getRecProgress() * 100.0f)) + "%";
            button = "Stop";
            colour = UI::rec;
            break;
        default:
            if (ex != nullptr && ex->isFinished())
            {
                text = ex->getMessage();
                colour = ex->didSucceed() ? UI::text : UI::rec;
                if (ex->didSucceed())
                    lastExport = ex->getOutput();
            }
            else if (ffmpegMissing)
            {
                text = "ffmpeg not found. Install it (winget install Gyan.FFmpeg), then reopen FL.";
                colour = UI::rec;
            }
            else
            {
                text = "Press REC, then play your beat in FL.";
            }
            break;
    }

    status.setText (text, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, colour);

    recButton.setButtonText (button);
    recButton.setEnabled (! (ex != nullptr && ! ex->isFinished()));
    showButton.setEnabled (lastExport.existsAsFile());
    recBarsBox.setEnabled (proc.getRecState() == RS::idle);
    aspectBox.setEnabled (proc.getRecState() == RS::idle);
}

void BeatVizEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = (float) juce::jlimit (0.001, 0.1, (now - lastFrameMs) * 0.001);
    lastFrameMs = now;

    // Drain everything the audio thread queued since the last frame.
    int got;
    while ((got = proc.getFifo().pull (pullBuffer.data(), (int) pullBuffer.size())) > 0)
        engine.push (pullBuffer.data(), got);

    engine.update (currentAnalysisSettings(), dt);

    if (++frameCount % 60 == 0)
    {
        const auto before = proc.getTimeline();
        proc.reloadProjectIfChanged();
        if (proc.getTimeline() != before)
            updateProjectUi();
    }

    updateRecordingUi();
    repaint (canvasBounds());
}

//==============================================================================
void BeatVizEditor::openProject (const juce::File& file)
{
    const auto result = proc.loadProject (file);
    if (result.failed())
    {
        projectLabel.setColour (juce::Label::textColourId, UI::rec);
        projectLabel.setText (result.getErrorMessage(), juce::dontSendNotification);
        return;
    }

    if (titleEdit.getText().trim().isEmpty())
        titleEdit.setText (file.getFileNameWithoutExtension(), juce::sendNotification);

    updateProjectUi();
    repaint();
}

void BeatVizEditor::updateProjectUi()
{
    const auto tl = proc.getTimeline();
    clearProjectButton.setEnabled (tl != nullptr);
    projectLabel.setColour (juce::Label::textColourId, tl != nullptr ? UI::text : UI::dim);

    if (tl == nullptr)
    {
        projectLabel.setText ("Lanes follow the audio. Load the .flp to use your channel names and exact note timing.",
                              juce::dontSendNotification);
        return;
    }

    juce::StringArray names;
    for (const auto& lane : tl->lanes)
        names.add (lane.name);

    projectLabel.setText (tl->fileName + (tl->looping ? " (pattern loop)" : "") + ":  " + names.joinIntoString (", ")
                              + ".  Updates when you save in FL.",
                          juce::dontSendNotification);
}

bool BeatVizEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".flp"))
            return true;
    return false;
}

void BeatVizEditor::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".flp"))
            return openProject (juce::File (f));
}
