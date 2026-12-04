// Host unit test for beat_grid.hpp: from synthetic Beat This! logits (beats
// and downbeats at known times) back to the tempo, phase and bar start.

#include "beat_grid.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;
constexpr double kFps = 50.0;

void expect(const char* what, bool ok, double got) {
  std::printf("%s %s (%.4f)\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok) ++failures;
}

// Logits with a bump (peak +6, like the model) on every beat and, on every
// fourth beat starting at barIndex, on the downbeat channel. Beats are placed
// between frames, so the fit has to find sub-frame positions.
struct Track {
  std::vector<float> beat, downbeat;
};

Track makeTrack(double bpm, double phase, int barIndex, double seconds, double jitterMs = 0.0) {
  Track t;
  const int frames = (int)(seconds * kFps);
  t.beat.assign((size_t)frames, -8.0f);
  t.downbeat.assign((size_t)frames, -8.0f);
  const double period = 60.0 / bpm;
  unsigned seed = 12345;
  int k = 0;
  for (double b = phase; b < seconds; b += period, ++k) {
    seed = seed * 1103515245u + 12345u;
    const double jitter = jitterMs * 1e-3 * (((seed >> 16) & 0x7fff) / 16384.0 - 1.0);
    const double at = (b + jitter) * kFps;
    const bool down = ((k - barIndex) % 4 + 4) % 4 == 0;
    for (int f = (int)at - 3; f <= (int)at + 4; ++f) {
      if (f < 0 || f >= frames) continue;
      const double d = (double)f - at;
      const float v = (float)(6.0 - 7.0 * d * d);
      t.beat[(size_t)f] = std::max(t.beat[(size_t)f], v);
      if (down) t.downbeat[(size_t)f] = std::max(t.downbeat[(size_t)f], v);
    }
  }
  return t;
}

double wrapDiff(double a, double b, double period) {
  double d = std::fmod(a - b, period);
  if (d > period / 2) d -= period;
  if (d < -period / 2) d += period;
  return d;
}

} // namespace

int main() {
  {
    // House at 124 BPM, first beat 0.237 s, bars start on the second beat.
    const Track t = makeTrack(124.0, 0.237, 1, 240.0, 6.0);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 85.0, 175.0);
    const double period = 60.0 / 124.0;
    expect("124 BPM found", g.ok && std::fabs(g.bpm - 124.0) < 0.01, g.bpm);
    expect("phase within 2 ms", std::fabs(wrapDiff(g.phaseSec, 0.237, period)) < 0.002,
           wrapDiff(g.phaseSec, 0.237, period));
    expect("bar starts on the second beat",
           g.barKnown && std::fabs(wrapDiff(g.barSec, 0.237 + period, 4 * period)) < 0.002, g.barSec);
  }
  {
    // A non-integer tempo stays as it is (no snapping to 128).
    const Track t = makeTrack(127.73, 0.05, 0, 300.0, 4.0);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 85.0, 175.0);
    expect("127.73 BPM kept", g.ok && std::fabs(g.bpm - 127.73) < 0.02, g.bpm);
    // Five minutes in, the grid is still on the beat.
    const double period = 60.0 / 127.73;
    const double late = 0.05 + 600 * period;
    const double gridLate = g.phaseSec + std::round((late - g.phaseSec) * g.bpm / 60.0) * 60.0 / g.bpm;
    expect("still on the beat after 600 beats", std::fabs(gridLate - late) < 0.01, gridLate - late);
  }
  {
    // 80 BPM detected, range 85-175: doubled to 160, phase still on the beats.
    const Track t = makeTrack(80.0, 0.4, 0, 180.0);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 85.0, 175.0);
    expect("80 BPM folds up to 160", g.ok && std::fabs(g.bpm - 160.0) < 0.01, g.bpm);
    expect("doubled grid keeps the beats", std::fabs(wrapDiff(g.phaseSec, 0.4, 60.0 / 160.0)) < 0.002,
           g.phaseSec);
  }
  {
    // 180 BPM, range 85-175: halved to 90, and of the two possible sets of
    // lines it keeps the one the downbeats are on.
    const Track t = makeTrack(180.0, 0.1, 2, 180.0);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 85.0, 175.0);
    const double beat180 = 60.0 / 180.0;
    const double downbeat = 0.1 + 2 * beat180;
    expect("180 BPM folds down to 90", g.ok && std::fabs(g.bpm - 90.0) < 0.01, g.bpm);
    expect("halved grid lands on the downbeats",
           std::fabs(wrapDiff(g.phaseSec, downbeat, 60.0 / 90.0)) < 0.002, g.phaseSec);
  }
  {
    // Range 98-195 keeps 180 as it is.
    const Track t = makeTrack(180.0, 0.1, 0, 120.0);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 98.0, 195.0);
    expect("180 BPM kept in 98-195", g.ok && std::fabs(g.bpm - 180.0) < 0.01, g.bpm);
  }
  {
    // No downbeat information: the bar is not claimed.
    Track t = makeTrack(128.0, 0.2, 0, 120.0);
    std::fill(t.downbeat.begin(), t.downbeat.end(), -8.0f);
    const beat_grid::Grid g = beat_grid::fit(t.beat, t.downbeat, kFps, 85.0, 175.0);
    expect("without downbeats the bar is unknown", g.ok && !g.barKnown, g.barKnown ? 1 : 0);
  }
  {
    // Silence: no grid.
    const std::vector<float> quiet(3000, -9.0f);
    const beat_grid::Grid g = beat_grid::fit(quiet, quiet, kFps, 85.0, 175.0);
    expect("no beats, no grid", !g.ok, g.ok ? 1 : 0);
  }
  {
    // Peak picking places a beat between frames.
    std::vector<float> l(50, -8.0f);
    const double at = 20.3;
    for (int f = 17; f <= 24; ++f) l[(size_t)f] = (float)(6.0 - 7.0 * (f - at) * (f - at));
    const std::vector<double> peaks = beat_grid::pickPeaks(l, kFps);
    expect("one peak, between frames",
           peaks.size() == 1 && std::fabs(peaks[0] * kFps - at) < 0.05, peaks.empty() ? -1 : peaks[0] * kFps);
  }

  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return EXIT_FAILURE;
  }
  std::printf("beat_grid: all tests passed\n");
  return EXIT_SUCCESS;
}
