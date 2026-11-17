#include "VideoExporter.h"

using namespace juce;

VideoExporter::VideoExporter (Job j)
    : Thread ("BeatViz video export"), job (std::move (j))
{
}

VideoExporter::~VideoExporter()
{
    stopThread (15000);
}

String VideoExporter::getMessage() const
{
    const ScopedLock sl (messageLock);
    return resultMessage;
}

void VideoExporter::finish (bool ok, const String& message)
{
    {
        const ScopedLock sl (messageLock);
        resultMessage = message;
    }
    succeeded.store (ok);
    progress.store (1.0f);
    finished.store (true);
}

File VideoExporter::findFfmpeg()
{
   #if JUCE_WINDOWS
    const String exe = "ffmpeg.exe";
    const String separator = ";";
   #else
    const String exe = "ffmpeg";
    const String separator = ":";
   #endif

    for (auto dir : StringArray::fromTokens (SystemStats::getEnvironmentVariable ("PATH", {}), separator, "\""))
    {
        dir = dir.trim();
        if (dir.isNotEmpty() && File::isAbsolutePath (dir))
            if (auto f = File (dir).getChildFile (exe); f.existsAsFile())
                return f;
    }

    // FL may have been started before ffmpeg was added to PATH, so check the usual spots too.
    StringArray candidates;
   #if JUCE_WINDOWS
    candidates.add (SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {}) + "\\Microsoft\\WinGet\\Links\\ffmpeg.exe");
    candidates.add ("C:\\ffmpeg\\bin\\ffmpeg.exe");
    candidates.add (SystemStats::getEnvironmentVariable ("ProgramFiles", "C:\\Program Files") + "\\ffmpeg\\bin\\ffmpeg.exe");
   #else
    candidates.add ("/opt/homebrew/bin/ffmpeg");
    candidates.add ("/usr/local/bin/ffmpeg");
   #endif

    for (auto& path : candidates)
        if (File::isAbsolutePath (path) && File (path).existsAsFile())
            return File (path);

    return {};
}

File VideoExporter::defaultOutputFile (const String& title)
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("BeatViz");
    dir.createDirectory();

    auto name = File::createLegalFileName (title.trim().isNotEmpty() ? title.trim() : String ("beatviz"));
    name = name.replaceCharacter (' ', '_');
    return dir.getChildFile (name + "_" + Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S") + ".mp4");
}

void VideoExporter::run()
{
    if (job.audio.getNumSamples() == 0)
        return finish (false, "Nothing was recorded.");

    auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("BeatViz_" + Uuid().toString());
    if (! tmp.createDirectory())
        return finish (false, "Couldn't create a temp folder.");

    const auto wav = tmp.getChildFile ("audio.wav");
    bool ok = writeWav (wav) && renderFrames (tmp) && runFfmpeg (tmp, wav);

    tmp.deleteRecursively();

    if (ok)
        finish (true, "Saved " + job.output.getFileName());
}

bool VideoExporter::writeWav (const File& file)
{
    WavAudioFormat wavFormat;
    std::unique_ptr<OutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
    {
        finish (false, "Couldn't write the audio file.");
        return false;
    }

    std::unique_ptr<AudioFormatWriter> writer (wavFormat.createWriterFor (stream.get(), job.sampleRate,
                                                                          (unsigned int) job.audio.getNumChannels(),
                                                                          24, {}, 0));
    if (writer == nullptr)
    {
        finish (false, "Couldn't create the WAV writer.");
        return false;
    }
    stream.release();   // the writer owns it now

    writer->writeFromAudioSampleBuffer (job.audio, 0, job.audio.getNumSamples());
    return true;
}

bool VideoExporter::renderFrames (const File& dir)
{
    const int totalSamples = job.audio.getNumSamples();
    const double seconds = totalSamples / job.sampleRate;
    const int numFrames = jmax (1, (int) std::ceil (seconds * job.fps));

    VisualEngine engine;
    engine.setFrameRate (job.fps);

    auto analysis = job.analysis;
    analysis.sampleRate = job.sampleRate;

    SceneInfo scene = job.scene;
    const TransportInfo start = job.scene.transport;

    std::vector<float> mono ((size_t) totalSamples);
    const int numCh = job.audio.getNumChannels();
    for (int i = 0; i < totalSamples; ++i)
    {
        float sum = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            sum += job.audio.getSample (ch, i);
        mono[(size_t) i] = sum / (float) numCh;
    }

    // Step through the take one video frame at a time.
    JPEGImageFormat jpeg;
    jpeg.setQuality (0.93f);

    Image frame (Image::RGB, job.width, job.height, true);
    int consumed = 0;

    for (int f = 0; f < numFrames; ++f)
    {
        if (threadShouldExit())
        {
            finish (false, "Export cancelled.");
            return false;
        }

        const int upTo = jmin (totalSamples, (int) std::llround ((f + 1) * job.sampleRate / job.fps));
        if (upTo > consumed)
            engine.push (mono.data() + consumed, upTo - consumed);
        consumed = upTo;

        engine.update (analysis, 1.0f / (float) job.fps);

        scene.transport = start;
        scene.transport.playing = true;
        scene.transport.ppq = start.ppq + (double) f / job.fps * start.bpm / 60.0;

        {
            Graphics g (frame);
            SceneRenderer::draw (g, frame.getBounds().toFloat(), engine, scene);
        }

        FileOutputStream out (dir.getChildFile (String::formatted ("f%06d.jpg", f)));
        if (! out.openedOk() || ! jpeg.writeImageToStream (frame, out))
        {
            finish (false, "Couldn't write video frames (disk full?).");
            return false;
        }

        progress.store (0.85f * (float) (f + 1) / (float) numFrames);
    }

    return true;
}

bool VideoExporter::runFfmpeg (const File& dir, const File& wav)
{
    job.output.deleteFile();

    StringArray args { job.ffmpeg.getFullPathName(),
                       "-y", "-hide_banner", "-loglevel", "error",
                       "-framerate", String (job.fps),
                       "-i", dir.getChildFile ("f%06d.jpg").getFullPathName(),
                       "-i", wav.getFullPathName(),
                       "-c:v", "libx264", "-preset", "medium", "-crf", "18", "-pix_fmt", "yuv420p",
                       "-c:a", "aac", "-b:a", "320k",
                       "-shortest", "-movflags", "+faststart",
                       job.output.getFullPathName() };

    ChildProcess proc;
    if (! proc.start (args, ChildProcess::wantStdOut | ChildProcess::wantStdErr))
    {
        finish (false, "Couldn't start ffmpeg at " + job.ffmpeg.getFullPathName());
        return false;
    }

    progress.store (0.9f);
    const auto log = proc.readAllProcessOutput();
    proc.waitForProcessToFinish (60000);

    if (proc.getExitCode() != 0 || ! job.output.existsAsFile())
    {
        finish (false, "ffmpeg failed: " + log.trim().getLastCharacters (200));
        return false;
    }

    return true;
}
