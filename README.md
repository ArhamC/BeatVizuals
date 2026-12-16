# BeatViz

<img src="docs/poster.jpg" alt="BeatViz poster: spectrum, track lanes, wave, scope and beat counter" width="360">

An audio-reactive "poster" visualizer for beats, made to be posted. It runs as a VST3 effect (plus a Standalone app) built with JUCE. Put it on an FL Studio mixer insert, and it shows a live animated canvas you can record straight to an MP4 at Reels/TikTok/YouTube sizes. Audio passes through untouched.

## What's on the poster

- **Title, artist, BPM and bar.beat counter.** The title kicks on the beat, and an underline stretches with loudness.
- **Spectrum**: 16–128 log-spaced bars with peak caps. There are three styles: bars, mirrored and blocks.
- **Track lane**: a scrolling 4-lane view (KICK / LOW / SNARE / HATS). It shows a note each time that frequency band hits, on a beat/bar grid synced to FL's tempo.
- **Wave**: the last 4 seconds of loudness as a rolling strip.
- **Scope**: an oscilloscope wrapped into a ring, or a radial spectrum burst. Its core pulses on the kick.
- **Beat**: a bar number, one dot per beat, and a level meter.

The layout adapts to the aspect ratio: portrait and square stack the modules in one column, and 16:9 splits into two columns.

## Track lanes from your FL project

By default, the TRACK lanes guess hits from the audio (KICK / LOW / SNARE / HATS frequency bands). For exact lanes, click **Load FL project...** (or drag the `.flp` onto the plugin). BeatViz then reads the project and:

- shows one lane per Channel rack channel that has notes, named as in FL (e.g. `808 KICK`, `808 CLAP`, `808 HIHAT`), up to 8 lanes,
- places every note from the patterns you put in the Playlist at its exact position, synced to FL's playhead,
- shows upcoming notes outlined, coming toward the hit line, and flashes each lane on its hits. The poster's kick pulse follows the lane named "kick",
- reloads by itself every time you save in FL (Ctrl+S), so pattern edits show up without reloading.

A project with an empty Playlist loops its first pattern. Audio-only projects (vocals and samples on the Playlist, no pattern notes) keep the audio-based lanes. To check what BeatViz will read from a project:

```powershell
build\flp_dump_artefacts\Release\flp_dump.exe "path\to\song.flp"
```

## Looks

There are six built-in themes: Bubblegum, Midnight, Acid, Paper, Sunset and Ice. **Randomize** rolls a new palette (light or dark) and new bar and ring styles. The look, title, artist, aspect and record length are saved with your FL project.

## Recording a video

1. Pick an aspect: 9:16 (1080×1920), 16:9 (1920×1080), 1:1 (1080×1080) or 4:5 (1080×1350).
2. Pick a length: 1–32 bars.
3. Press **REC**. Then press play in FL. Recording starts with playback and stops after that many bars. Stopping FL early keeps what was captured.
4. BeatViz renders the take at 30 fps, frame by frame, offline, using the same drawing code as the live view. Because each frame is computed from the recorded audio, the picture stays in sync with the sound. ffmpeg then encodes it to H.264 + AAC 320k.
5. The file lands in `Documents\BeatViz\<title>_<date>_<time>.mp4`. **Show file** opens it in Explorer.

Rendering runs in the background, and closing the plugin window doesn't cancel it.

**Video export needs ffmpeg.** Install it once, then restart FL:

```powershell
winget install Gyan.FFmpeg
```

## Build

You need Visual Studio 2022 with the **Desktop development with C++** workload. Add it with Visual Studio Installer → Modify (it includes CMake). Git must be on PATH, because JUCE 8.0.4 is fetched from GitHub on the first configure.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1
```

The output goes to `build\BeatViz_artefacts\Release\`:
- `VST3\BeatViz.vst3`: the plugin
- `Standalone\BeatViz.exe`: a test app that listens to your audio input. It has no transport, so REC starts immediately.

## Use in FL Studio

1. Copy `BeatViz.vst3` (it's a folder) into `C:\Program Files\Common Files\VST3\`. This needs admin rights. You can also point FL at any folder: *Options → Manage plugins → Plugin search paths*.
2. In *Manage plugins*, click **Find installed plugins**, then star BeatViz.
3. Load it on the **Master** insert so the visuals and the recording cover the whole beat.

## Controls

| Control | What it does |
|---|---|
| Bars | Number of spectrum bars (16–128) |
| Release | How fast bars fall (30–2000 ms) |
| Floor | Quietest level shown (−120 to −30 dB). This also sets how loud a hit must be to show up in the track lanes |
| Tilt | Lifts the highs (0–6 dB/oct around 1 kHz) so hats read next to the 808 |

## Layout

```
Source/
  PluginProcessor.*   pass-through audio, host transport, bar-synced capture
  SampleFifo.h        lock-free queue from the audio thread to the UI
  SpectrumAnalyzer.*  FFT, log bars, attack/release, peak hold, band power
  VisualEngine.*      per-frame state: spectrum, lane hit detection, waveform, levels
  Look.*              themes and Randomize
  SceneRenderer.*     draws the poster (shared by the live view and the exporter)
  VideoExporter.*     offline frame render, then ffmpeg mux to MP4
  PluginEditor.*      controls and live preview
```
