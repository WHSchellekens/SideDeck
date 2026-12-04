#pragma once

// The Android analyzer: tempo, beat grid and bar lines from Beat This! (a
// neural beat and downbeat tracker, MIT, ISMIR 2024) on the whole track, the
// key from libKeyFinder. Built only where SIDEDECK_NEURAL_ANALYSIS is defined
// (the Android CMake); iOS keeps the Queen Mary analyzer in analyze.hpp.
//
// The model file comes from Flutter's assets (dj_set_beat_model) and is
// loaded on the first analysis. Anything missing (runtime, model, a usable
// result) falls back to Queen Mary for the grid; the key is libKeyFinder's
// either way.

#ifdef SIDEDECK_NEURAL_ANALYSIS

#include "analysis_result.hpp"
#include "beat_grid.hpp"
#include "beat_model.hpp"
#include "grid_phase.hpp"
#include "key_finder.hpp"
#include "log.hpp"
#include "mel_frontend.hpp"

#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace neural {

// Bumped whenever results change enough that cached analyses should be redone.
constexpr const char* kAnalyzerName = "beatthis-small-1";

struct State {
  std::mutex mutex;
  std::vector<unsigned char> bytes; // until the model is loaded
  std::unique_ptr<beat_model::Model> model;
  bool failed = false;
  std::string libraryPath = "libonnxruntime.so";
};

inline State& state() {
  static State s;
  return s;
}

inline void setModel(const void* data, size_t size) {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.model.reset();
  s.failed = false;
  const auto* p = static_cast<const unsigned char*>(data);
  s.bytes.assign(p, p + size);
}

// Tests point this at a desktop build of ONNX Runtime.
inline void setLibraryPath(const std::string& path) {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.libraryPath = path;
}

// The model will be (or was) used: it is set and has not failed to load.
inline bool available() {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return !s.failed && (s.model != nullptr || !s.bytes.empty());
}

inline int inferenceThreads() {
  const unsigned cores = std::thread::hardware_concurrency();
  return (int)std::max(1u, std::min(4u, cores / 2));
}

// The loaded model, loading it on first use; null when it can't run.
inline beat_model::Model* model() {
  State& s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (s.model) {
    return s.model.get();
  }
  if (s.failed || s.bytes.empty()) {
    return nullptr;
  }
  auto m = std::make_unique<beat_model::Model>();
  std::string error;
  if (!m->load(s.bytes.data(), s.bytes.size(), s.libraryPath.c_str(), inferenceThreads(), error)) {
    LOGE("beat model unavailable, using Queen Mary: %s", error.c_str());
    s.failed = true;
    s.bytes.clear();
    s.bytes.shrink_to_fit();
    return nullptr;
  }
  s.bytes.clear();
  s.bytes.shrink_to_fit();
  s.model = std::move(m);
  return s.model.get();
}

} // namespace neural

// Tempo, grid and bar lines from the beat tracker. mono: the whole track at
// 22050 Hz. False when the model can't run or finds no steady beat; the
// caller then uses Queen Mary.
inline bool analyzeGridNeural(const float* mono, int frames, float sampleRate, float bpmMin,
                              float bpmMax, AnalysisResult& out) {
  if (!mono || (int)std::lround(sampleRate) != mel::kSampleRate) {
    return false;
  }
  beat_model::Model* model = neural::model();
  if (!model) {
    return false;
  }
  const std::vector<float> spect = mel::logMel(mono, frames);
  const int spectFrames = (int)(spect.size() / mel::kBands);
  if (spectFrames < 4 * mel::kFps) {
    return false;
  }
  std::vector<float> beat;
  std::vector<float> downbeat;
  std::string error;
  if (!model->predict(spect.data(), spectFrames, beat, downbeat, error)) {
    LOGE("beat model failed, using Queen Mary: %s", error.c_str());
    return false;
  }
  const beat_grid::Grid grid = beat_grid::fit(beat, downbeat, (double)mel::kFps, bpmMin, bpmMax);
  if (!grid.ok) {
    return false;
  }
  const double period = 60.0 / grid.bpm;
  const double duration = (double)frames / (double)sampleRate;

  // The model places beats to within a frame (20 ms); the kick transients
  // settle the last few milliseconds.
  const grid_phase::KickEnvelope env =
      grid_phase::buildKickEnvelope(mono, frames, 1, (double)sampleRate);
  const double phase =
      grid_phase::bestPhaseNear(env, period, duration, grid.phaseSec, 0.025);
  double shift = phase - grid.phaseSec;
  shift -= std::round(shift / period) * period;
  const double bar = std::fmod(grid.barSec + shift + 4.0 * period, 4.0 * period);

  out.bpm = (float)grid.bpm;
  // Phrase lines count from the first downbeat the track plays; when the
  // downbeats don't agree, from its first audible beat (as before).
  out.beatOffsetSec =
      grid.barKnown
          ? (float)grid_phase::firstAudibleLine(mono, frames, 1, (double)sampleRate, bar,
                                                4.0 * period)
          : (float)grid_phase::firstAudibleLine(mono, frames, 1, (double)sampleRate, phase,
                                                period);
  out.beats.clear();
  for (double t = phase; t < duration; t += period) {
    out.beats.push_back((float)t);
  }
  LOGI("beat model: %.2f BPM, phase %.3f s, bar %s at %.3f s", grid.bpm, phase,
       grid.barKnown ? "from downbeats" : "from first beat", (double)out.beatOffsetSec);
  return true;
}

#endif // SIDEDECK_NEURAL_ANALYSIS
