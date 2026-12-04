// Host unit test for key_finder.hpp: libKeyFinder on its qm-dsp FFT backend
// (fftadapter_qm.cpp) names the key of plain chord progressions, and the key
// numbering maps onto SideDeck's.

#include "key_finder.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;
constexpr double kPi = 3.14159265358979323846;
constexpr float kRate = 22050.0f;

void expect(const char* what, bool ok, double got) {
  std::printf("%s %s (%.0f)\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok) ++failures;
}

double midiHz(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }

// Chords of a few seconds each, every note with three harmonics.
std::vector<float> progression(const std::vector<std::vector<int>>& chords, double secondsEach) {
  std::vector<float> x;
  for (int rep = 0; rep < 3; ++rep) {
    for (const auto& chord : chords) {
      const int n = (int)(secondsEach * kRate);
      for (int i = 0; i < n; ++i) {
        const double t = (double)i / kRate;
        double v = 0.0;
        for (int note : chord) {
          for (int h = 1; h <= 3; ++h) {
            v += (0.25 / h) * std::sin(2 * kPi * midiHz(note) * h * t);
          }
        }
        x.push_back((float)(v * 0.3));
      }
    }
  }
  return x;
}

} // namespace

int main() {
  expect("A major maps to 9", key_finder::fromKeyFinder(0) == 9, key_finder::fromKeyFinder(0));
  expect("A minor maps to 21", key_finder::fromKeyFinder(1) == 21, key_finder::fromKeyFinder(1));
  expect("C major maps to 0", key_finder::fromKeyFinder(6) == 0, key_finder::fromKeyFinder(6));
  expect("Ab minor maps to 20", key_finder::fromKeyFinder(23) == 20, key_finder::fromKeyFinder(23));
  expect("silence is unknown", key_finder::fromKeyFinder(24) == -1, key_finder::fromKeyFinder(24));

  // A minor: Am - F - C - G - Am - Dm - E.
  const std::vector<float> am = progression(
      {{57, 60, 64}, {53, 57, 60}, {48, 52, 55}, {55, 59, 62}, {57, 60, 64}, {50, 53, 57}, {52, 56, 59}},
      2.0);
  const int keyAm = key_finder::estimateKey(am.data(), (int)am.size(), kRate);
  expect("A minor progression", keyAm == 21, keyAm);

  // D major: D - G - A - D - Bm - G - A.
  const std::vector<float> d = progression(
      {{50, 54, 57}, {55, 59, 62}, {57, 61, 64}, {50, 54, 57}, {59, 62, 66}, {55, 59, 62}, {57, 61, 64}},
      2.0);
  const int keyD = key_finder::estimateKey(d.data(), (int)d.size(), kRate);
  expect("D major progression", keyD == 2, keyD);

  const std::vector<float> silent((size_t)kRate * 10, 0.0f);
  const int keySilent = key_finder::estimateKey(silent.data(), (int)silent.size(), kRate);
  expect("silence has no key", keySilent == -1, keySilent);

  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return EXIT_FAILURE;
  }
  std::printf("key_finder: all tests passed\n");
  return EXIT_SUCCESS;
}
