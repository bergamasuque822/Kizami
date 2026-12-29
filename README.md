# Kizami

**Home page and downloads / 公式サイト・ダウンロード: https://bergamasuque822.github.io/Kizami/**

A sampling beat maker. Open a recording, choose a few seconds, chop it into slices and place them on a step grid. Layer a second recording, a bass line and drums on top, each with its own effects, then export the loop as WAV or MP3.

![Kizami, bass layer](docs/screenshot.png)

- Windows: VST3 plug-in and standalone app (64 bit). [Download](https://github.com/bergamasuque822/Kizami/releases/latest/download/Kizami-Windows.zip).
- Browser and phone: [open it here](https://bergamasuque822.github.io/Kizami/web/). The source is in the `web` folder. It needs no installation and no build step.

Kizami is a beta. It passes its own tests and pluginval at strictness 8, but has seen little use on real machines so far. Reports are welcome in Issues.

## Features

- 2 to 32 slices, even or snapped to attacks, with cuts you can drag
- Separate bars and steps per bar for each layer, linked steps for long notes, random Shuffle
- Sample2, a second recording with its own cuts, pattern and effects
- Bass layer with four built-in sounds (Sub, Saw, Pluck, Acid) over two octaves, by key or with all twelve notes
- FX page: play up to two of Filter, Slicer, Loop, Reverb, Delay, Flanger and Crush on the whole mix with your fingers, and record the moves on a timeline
- Mixer with a fader, a meter and a mute for every layer. Moves can be recorded on a timeline of up to 32 bars
- Twelve built-in drum sounds, all synthesised, or load your own
- Playable pads that record into the pattern (Click or Hold)
- Drive, low pass, high pass, reverb, pump and output for each layer
- WAV (16, 24, 32 bit float) and MP3 export up to 48 kHz

No recordings are included.

## Install on Windows

1. Copy the `Kizami.vst3` folder to `C:\Program Files\Common Files\VST3`, or run `Kizami.exe`.
2. The files are not code-signed, so Windows may show a warning the first time.

## Build

You need CMake 3.22 or later and Visual Studio 2022 with C++. JUCE 7.0.12 is downloaded for you.

```
cmake -B build
cmake --build build --config Release
```

To run the browser version locally, serve the `web` folder: `python -m http.server -d web`.

## 日本語

録音を刻んでビートを作るサンプラーです。Windows の VST3 とスタンドアローン、ブラウザー版（スマホ対応）があります。
使い方は [docs/manual.ja.txt](docs/manual.ja.txt) を見てください。

## Contact / お問い合わせ

otakimaybe@gmail.com, or Issues.

## Licence

Copyright (C) 2026 Sakamoto Mahito (坂本真人). GPL-3.0-or-later. See [LICENSE](LICENSE). Beats you make with Kizami are not covered by it.
Kizami uses JUCE, the Steinberg VST 3 SDK, LAME, lamejs and Barlow. Their terms are in [Assets/THIRD-PARTY-LICENSES.txt](Assets/THIRD-PARTY-LICENSES.txt) and [web/THIRD-PARTY-LICENSES.txt](web/THIRD-PARTY-LICENSES.txt).

VST is a registered trademark of Steinberg Media Technologies GmbH.
