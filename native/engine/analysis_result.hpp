#pragma once

#include <vector>

struct AnalysisResult {
  float bpm = 120.0f;
  float beatOffsetSec = 0.0f;
  int key = -1; // 0..11 major, 12..23 minor; -1 unknown
  std::vector<float> beats; // seconds
};
