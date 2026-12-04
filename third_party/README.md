# Vendored dependencies

## Signalsmith Stretch — MIT
- Path: `third_party/signalsmith-stretch`
- Upstream: https://github.com/Signalsmith-Audio/signalsmith-stretch
- Used for: keylock time-stretch (pitch held while tempo changes)

## Signalsmith Linear — MIT
- Path: `third_party/signalsmith-linear`
- Upstream: https://github.com/Signalsmith-Audio/linear
- Used for: FFT / STFT inside Signalsmith Stretch

## Oboe — Apache-2.0
- Path: `third_party/oboe`
- Used for: Android low-latency audio I/O

## dr_libs (dr_mp3 / dr_wav / dr_flac) — Public domain / MIT-0
- Path: `third_party/dr_libs`
- Used for: MP3 / WAV / FLAC decode

## libogg — BSD-style
- Path: `third_party/ogg`
- Upstream: https://github.com/xiph/ogg (v1.3.5)
- Used for: Ogg container demux (Opus, Vorbis)
- Vendored subset: sources + CMake + COPYING (no CI/docs/examples).
  `ogg.pc.in` kept because upstream CMake still configures it.

## libopus — BSD-style
- Path: `third_party/opus`
- Upstream: https://github.com/xiph/opus (v1.5.2; DNN weights omitted)
- Used for: Opus decode
- Vendored subset: celt/silk/src + CMake + COPYING (no tests/meson/CI).
  `Makefile.am` and `lpcnet_*.mk` kept because upstream CMake parses them
  even when DNN/tests are disabled.

## opusfile — BSD-style
- Path: `third_party/opusfile`
- Upstream: https://github.com/xiph/opusfile (v0.12)
- Used for: seekable Opus-in-Ogg decode (`.opus` / Opus `.ogg`)
- Built without HTTP/OpenSSL (`http.c` not compiled)
- Vendored subset: decode sources + COPYING (no examples/CI)

## libvorbis / vorbisfile — BSD-style
- Path: `third_party/vorbis`
- Upstream: https://github.com/xiph/vorbis (v1.3.7)
- Used for: seekable Ogg Vorbis decode (`.ogg`)
- Decode-only subset: lib sources + `vorbisfile` + public headers + COPYING
  (no vorbisenc, books/, modes/, docs, examples, or upstream CMake)

## qm-dsp (beat + key subset) — GPL-2.0-or-later
- Path: `third_party/qm-dsp`
- Upstream: https://github.com/c4dm/qm-dsp
- Used for: Queen Mary TempoTrackV2 raw beats; GetKeyMode (chromagram / ConstantQ)
- Constant-tempo BPM: Mixxx BeatUtils port in `native/engine/beat_utils.hpp`
- kissfft inside `ext/kissfft` is BSD-3-Clause

## libKeyFinder — GPL-3.0-or-later
- Path: `third_party/libkeyfinder`
- Upstream: https://github.com/mixxxdj/libkeyfinder (941e517, v2.2.8)
- Used for: key detection on Android (`native/engine/key_finder.hpp`)
- Vendored subset: `src/` + LICENSE + README (no tests, examples, packaging)
- Changed: `src/fftadapter.cpp` (FFTW) is replaced by `src/fftadapter_qm.cpp`,
  the same adapter on qm-dsp's FFTReal (kissfft), so no FFTW is needed.
  Built by `third_party/libkeyfinder.cmake`.

## ONNX Runtime C API headers — MIT
- Path: `third_party/onnxruntime/include`
- Upstream: the headers in Maven `com.microsoft.onnxruntime:onnxruntime-android:1.32.0`
- Used for: running the Beat This! model (`native/engine/beat_model.hpp`). The
  library itself comes from that AAR (Gradle) and is opened with dlopen, so
  nothing links against it; any runtime with C API version 17 or newer works.

## Beat This! model — MIT
- Path: `assets/models/beat_this_small.onnx` (+ `LICENSE-beat_this.txt`)
- Upstream: https://github.com/CPJKU/beat_this ("small0" checkpoint)
- Made by `tool/export_beat_this.py`, which checks the export against PyTorch
