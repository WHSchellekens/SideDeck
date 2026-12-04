// End-to-end host test for the Android analyzer's beat grid: a synthetic 4/4
// track through the resampler, log-mel, the Beat This! ONNX model (desktop
// ONNX Runtime) and the grid fit. Needs ONNX Runtime, so it only runs when
// SIDEDECK_ORT_LIB points at libonnxruntime.so; otherwise it reports a skip.
// SIDEDECK_DUMP=<file> writes the frame logits for comparison with PyTorch.

#define SIDEDECK_NEURAL_ANALYSIS 1
#include "analyze_neural.hpp"
#include "resample.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

#ifndef SIDEDECK_MODEL_PATH
#define SIDEDECK_MODEL_PATH "assets/models/beat_this_small.onnx"
#endif

namespace {

int failures = 0;
constexpr double kPi = 3.14159265358979323846;

void expect(const char* what, bool ok, double got) {
  std::printf("%s %s (%.4f)\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok) ++failures;
}

// Kick on every beat, clap on 2 and 4, open hat on the offbeat, a crash on
// each downbeat. Rendered at 44.1 kHz like a real file.
std::vector<float> makeTrack(double bpm, double firstBeat, double seconds, int rate) {
  const int n = (int)(seconds * rate);
  std::vector<float> x((size_t)n, 0.0f);
  const double period = 60.0 / bpm;
  unsigned seed = 1;
  auto noise = [&]() {
    seed = seed * 1664525u + 1013904223u;
    return ((seed >> 9) & 0x3fff) / 8192.0 - 1.0;
  };
  int k = 0;
  for (double b = firstBeat; b < seconds; b += period, ++k) {
    const int start = (int)(b * rate);
    for (int i = 0; i < (int)(0.25 * rate) && start + i < n; ++i) {
      const double t = (double)i / rate;
      const double f = 50.0 + 90.0 * std::exp(-t * 40.0);
      x[(size_t)(start + i)] += (float)(0.9 * std::exp(-t * 14.0) * std::sin(2 * kPi * f * t));
    }
    if (k % 4 == 1 || k % 4 == 3) {
      for (int i = 0; i < (int)(0.12 * rate) && start + i < n; ++i) {
        x[(size_t)(start + i)] += (float)(0.35 * std::exp(-(double)i / rate * 30.0) * noise());
      }
    }
    if (k % 4 == 0) {
      for (int i = 0; i < (int)(0.6 * rate) && start + i < n; ++i) {
        x[(size_t)(start + i)] += (float)(0.15 * std::exp(-(double)i / rate * 5.0) * noise());
      }
    }
    const int off = (int)((b + period / 2) * rate);
    for (int i = 0; i < (int)(0.05 * rate) && off + i < n; ++i) {
      x[(size_t)(off + i)] += (float)(0.2 * std::exp(-(double)i / rate * 60.0) * noise());
    }
  }
  return x;
}

} // namespace

int main() {
  const char* lib = std::getenv("SIDEDECK_ORT_LIB");
  if (!lib || !*lib) {
    std::printf("beat_model: skipped (set SIDEDECK_ORT_LIB to libonnxruntime.so)\n");
    return EXIT_SUCCESS;
  }
  std::ifstream f(SIDEDECK_MODEL_PATH, std::ios::binary);
  const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)),
                                         std::istreambuf_iterator<char>());
  expect("model file read", !bytes.empty(), (double)bytes.size());
  neural::setLibraryPath(lib);
  neural::setModel(bytes.data(), bytes.size());

  const double bpm = 126.0, firstBeat = 0.31;
  const std::vector<float> src = makeTrack(bpm, firstBeat, 75.0, 44100);
  SincResampler rs(44100, 22050);
  std::vector<float> mono;
  rs.push(src.data(), src.size(), mono);
  rs.finish(mono);

  if (const char* dump = std::getenv("SIDEDECK_DUMP")) {
    // Audio and logits, for tool-side comparison with PyTorch.
    const std::vector<float> spect = mel::logMel(mono.data(), (int)mono.size());
    std::vector<float> beat, down;
    std::string error;
    neural::model()->predict(spect.data(), (int)(spect.size() / mel::kBands), beat, down, error);
    std::ofstream out(dump, std::ios::binary);
    const int n = (int)mono.size(), frames = (int)beat.size();
    out.write((const char*)&n, sizeof n);
    out.write((const char*)mono.data(), (std::streamsize)(mono.size() * sizeof(float)));
    out.write((const char*)&frames, sizeof frames);
    out.write((const char*)beat.data(), (std::streamsize)(beat.size() * sizeof(float)));
    out.write((const char*)down.data(), (std::streamsize)(down.size() * sizeof(float)));
  }

  AnalysisResult r;
  const bool ok = analyzeGridNeural(mono.data(), (int)mono.size(), 22050.0f, 85.0f, 175.0f, r);
  expect("beat model ran", ok, ok ? 1 : 0);
  expect("tempo 126 BPM", std::fabs(r.bpm - bpm) < 0.05, r.bpm);
  const double period = 60.0 / bpm;
  double d = std::fmod(r.beatOffsetSec - firstBeat, period);
  if (d > period / 2) d -= period;
  if (d < -period / 2) d += period;
  expect("grid on the kicks (within 10 ms)", std::fabs(d) < 0.010, d);
  // The crash marks beat 1: the bar should start on a kick k = 0 (mod 4).
  const double beatsIn = (r.beatOffsetSec - firstBeat) / period;
  std::printf("     bar starts on beat %.2f of the pattern\n", std::fmod(beatsIn + 400.0, 4.0));

  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return EXIT_FAILURE;
  }
  std::printf("beat_model: all tests passed\n");
  return EXIT_SUCCESS;
}
