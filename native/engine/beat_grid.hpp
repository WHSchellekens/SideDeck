#pragma once

// From Beat This!'s frame-wise beat and downbeat logits to one DJ beat grid: a
// constant tempo, where its beats fall, and which beat starts the bar.
//
// DJ tracks keep one tempo, so instead of following each detected beat the
// grid is fitted to all of them: Mixxx's constant-region tempo (beat_utils) on
// the beat peaks, folded into the user's BPM range, then the phase from the
// median offset of every beat, so the grid still holds at the end of the
// track. The bar starts on whichever of the four beat positions collects the
// most downbeat probability. Host-tested in test/beat_grid_test.cpp.

#include "beat_utils.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace beat_grid {

struct Grid {
  bool ok = false;
  double bpm = 0.0;
  double phaseSec = 0.0; // a beat, in [0, one beat)
  double barSec = 0.0;   // a downbeat, in [0, four beats)
  bool barKnown = false; // the downbeats clearly agreed on a bar start
};

inline double sigmoid(double x) { return 1.0 / (1.0 + std::exp(-x)); }

// Beat This!'s "minimal" peak picking: local maxima within +/-3 frames whose
// logit is above 0 (probability above 0.5), adjacent ones merged into their
// mean. A parabola through each single-frame peak and its neighbours then
// places it between frames. Returns seconds.
inline std::vector<double> pickPeaks(const std::vector<float>& logits, double fps) {
  const int n = (int)logits.size();
  std::vector<int> frames;
  for (int i = 0; i < n; ++i) {
    const float v = logits[(size_t)i];
    if (!(v > 0.0f)) {
      continue;
    }
    bool isMax = true;
    for (int k = std::max(0, i - 3); k <= std::min(n - 1, i + 3); ++k) {
      if (logits[(size_t)k] > v) {
        isMax = false;
        break;
      }
    }
    if (isMax) {
      frames.push_back(i);
    }
  }
  std::vector<double> out;
  if (frames.empty()) {
    return out;
  }
  // deduplicate_peaks(width=1): running mean of peaks within one frame of it.
  auto emit = [&](double p, int count) {
    double pos = p;
    const int i = (int)p;
    if (count == 1 && i > 0 && i + 1 < n) {
      const double a = logits[(size_t)i - 1];
      const double b = logits[(size_t)i];
      const double c = logits[(size_t)i + 1];
      const double den = a - 2.0 * b + c;
      if (den < 0.0) {
        pos += std::max(-0.5, std::min(0.5, 0.5 * (a - c) / den));
      }
    }
    out.push_back(pos / fps);
  };
  double p = frames[0];
  int count = 1;
  for (size_t j = 1; j < frames.size(); ++j) {
    const double f = frames[j];
    if (f - p <= 1.0) {
      ++count;
      p += (f - p) / count;
    } else {
      emit(p, count);
      p = f;
      count = 1;
    }
  }
  emit(p, count);
  return out;
}

// Largest logit within one frame of time t.
inline double logitAt(const std::vector<float>& logits, double fps, double t) {
  const int i = (int)std::lround(t * fps);
  double best = -1000.0;
  for (int k = i - 1; k <= i + 1; ++k) {
    if (k >= 0 && k < (int)logits.size()) {
      best = std::max(best, (double)logits[(size_t)k]);
    }
  }
  return best;
}

inline double median(std::vector<double> v) {
  if (v.empty()) {
    return 0.0;
  }
  const size_t mid = v.size() / 2;
  std::nth_element(v.begin(), v.begin() + (std::ptrdiff_t)mid, v.end());
  return v[mid];
}

// Offset that puts a grid of this period on the beats: median residual of the
// beats near a line, so stray peaks between beats don't pull it.
inline double refinePhase(const std::vector<double>& beats, double phase, double period) {
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<double> residuals;
    residuals.reserve(beats.size());
    for (double t : beats) {
      const double r = t - (phase + std::round((t - phase) / period) * period);
      if (std::fabs(r) < 0.2 * period) {
        residuals.push_back(r);
      }
    }
    if (residuals.size() < 4) {
      break;
    }
    phase += median(residuals);
  }
  phase = std::fmod(phase, period);
  return phase < 0.0 ? phase + period : phase;
}

// The grid for one track. bpmMin/bpmMax: the user's BPM range; a tempo outside
// it is doubled or halved until it fits.
inline Grid fit(const std::vector<float>& beat, const std::vector<float>& downbeat, double fps,
                double bpmMin, double bpmMax) {
  Grid g;
  const std::vector<double> beats = pickPeaks(beat, fps);
  if (beats.size() < 8 || fps <= 0.0) {
    return g;
  }
  constexpr double kRate = 22050.0; // beat_utils works in frames of this rate
  std::vector<double> frames;
  frames.reserve(beats.size());
  for (double t : beats) {
    frames.push_back(t * kRate);
  }
  const beat_utils::ConstTempo tempo = beat_utils::constTempoFromBeats(frames, kRate);
  if (tempo.bpm < 1.0) {
    return g;
  }
  const double detectedPeriod = 60.0 / tempo.bpm;
  double phase =
      beat_utils::anchorNearStart(tempo.firstBeatFrames, tempo.bpm, kRate, frames) / kRate;
  phase = refinePhase(beats, phase, detectedPeriod);

  double bpm = tempo.bpm;
  if (bpmMin > 0.0 && bpmMax > 2.0 * bpmMin - 1e-9) {
    while (bpm < bpmMin) {
      bpm *= 2.0;
    }
    while (bpm > bpmMax) {
      bpm *= 0.5;
    }
  }
  const double period = 60.0 / bpm;
  const double duration = (double)beat.size() / fps;

  // Halved tempo: every other detected beat is a grid line. Keep the set of
  // lines the downbeats (and then the beats) favour.
  if (period > detectedPeriod * 1.5) {
    const int choices = (int)std::lround(period / detectedPeriod);
    double bestScore = -1.0;
    double bestPhase = phase;
    for (int c = 0; c < choices; ++c) {
      const double cand = phase + c * detectedPeriod;
      double score = 0.0;
      for (double t = cand; t < duration; t += period) {
        score += sigmoid(logitAt(downbeat, fps, t)) + 0.25 * sigmoid(logitAt(beat, fps, t));
      }
      if (score > bestScore) {
        bestScore = score;
        bestPhase = cand;
      }
    }
    phase = std::fmod(bestPhase, period);
  } else {
    phase = std::fmod(phase, period);
  }

  // Bar: which of the four positions the downbeats land on.
  double score[4] = {0.0, 0.0, 0.0, 0.0};
  int k = 0;
  for (double t = phase; t < duration; t += period, ++k) {
    score[k % 4] += sigmoid(logitAt(downbeat, fps, t));
  }
  int best = 0;
  for (int r = 1; r < 4; ++r) {
    if (score[r] > score[best]) {
      best = r;
    }
  }
  double second = 0.0;
  for (int r = 0; r < 4; ++r) {
    if (r != best) {
      second = std::max(second, score[r]);
    }
  }
  g.ok = true;
  g.bpm = bpm;
  g.phaseSec = phase;
  g.barSec = phase + best * period;
  g.barKnown = score[best] >= 2.0 && score[best] > 1.5 * second;
  return g;
}

} // namespace beat_grid
