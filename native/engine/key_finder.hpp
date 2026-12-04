#pragma once

// Key of a whole track with libKeyFinder (GPLv3; the detector Mixxx offers
// next to Queen Mary's, and the better of the two). The track goes in through
// its progressive API in chunks, so libKeyFinder never copies all of it.
// Host-tested in test/key_finder_test.cpp.

#include "keyfinder.h" // third_party/libkeyfinder/src

#include <algorithm>
#include <cmath>

namespace key_finder {

// libKeyFinder: 0 = A major, 1 = A minor, 2 = Bb major ... 23 = Ab minor,
// 24 = silence. SideDeck: 0..11 major and 12..23 minor, from C; -1 unknown.
inline int fromKeyFinder(int k) {
  if (k < 0 || k >= 24) {
    return -1;
  }
  const int tonic = (9 + k / 2) % 12; // A is 9 semitones above C
  return k % 2 == 0 ? tonic : tonic + 12;
}

inline int estimateKey(const float* mono, int frames, float sampleRate) {
  if (!mono || frames < 1 || sampleRate < 1.0f) {
    return -1;
  }
  try {
    KeyFinder::KeyFinder finder;
    KeyFinder::Workspace workspace;
    const int chunk = std::max(1, (int)(sampleRate * 20.0f));
    for (int pos = 0; pos < frames; pos += chunk) {
      const int n = std::min(chunk, frames - pos);
      KeyFinder::AudioData audio;
      audio.setFrameRate((unsigned int)std::lround(sampleRate));
      audio.setChannels(1);
      audio.addToSampleCount((unsigned int)n);
      for (int i = 0; i < n; ++i) {
        audio.setSample((unsigned int)i, (double)mono[pos + i]);
      }
      finder.progressiveChromagram(audio, workspace);
    }
    finder.finalChromagram(workspace);
    return fromKeyFinder((int)finder.keyOfChromagram(workspace));
  } catch (...) {
    return -1;
  }
}

} // namespace key_finder
