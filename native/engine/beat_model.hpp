#pragma once

// Runs Beat This! (assets/models/beat_this_small.onnx, see
// tool/export_beat_this.py) with ONNX Runtime. The runtime is opened with
// dlopen on first use (on Android the libonnxruntime.so packaged by the
// onnxruntime-android AAR), so nothing links against it: when it is missing
// the analyzer falls back to Queen Mary. Only ONNX Runtime's C API is used,
// through its function table.
//
// Long tracks run in chunks like the reference inference (split_predict_
// aggregate): 1500 frames (30 s), 6 frames dropped at each chunk edge where
// the model was not trained, the earlier chunk winning where two overlap.

#include "onnxruntime_c_api.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace beat_model {

constexpr int kBands = 128;
constexpr int kChunk = 1500;
constexpr int kBorder = 6;
// The oldest C API with everything used here; newer runtimes serve it too.
constexpr uint32_t kApiVersion = 17;

// Start of every chunk, as split_piece(avoid_short_end=True) makes them.
inline std::vector<int> chunkStarts(int frames) {
  std::vector<int> starts;
  for (int s = -kBorder; s < frames - kBorder; s += kChunk - 2 * kBorder) {
    starts.push_back(s);
  }
  if (!starts.empty() && frames > kChunk - 2 * kBorder) {
    starts.back() = frames - (kChunk - kBorder);
  }
  return starts;
}

class Model {
 public:
  Model() = default;
  Model(const Model&) = delete;
  Model& operator=(const Model&) = delete;
  ~Model() { release(); }

  bool load(const void* bytes, size_t size, const char* libPath, int threads, std::string& error) {
    release();
    lib_ = dlopen(libPath, RTLD_NOW | RTLD_LOCAL);
    if (!lib_) {
      const char* why = dlerror();
      error = std::string("dlopen ") + libPath + ": " + (why ? why : "failed");
      return false;
    }
    using GetApiBase = const OrtApiBase* (*)();
    auto getBase = reinterpret_cast<GetApiBase>(dlsym(lib_, "OrtGetApiBase"));
    const OrtApiBase* base = getBase ? getBase() : nullptr;
    api_ = base ? base->GetApi(kApiVersion) : nullptr;
    if (!api_) {
      error = "ONNX Runtime has no C API version 17";
      release();
      return false;
    }
    OrtSessionOptions* options = nullptr;
    const bool ok =
        check(api_->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "sidedeck", &env_), error) &&
        check(api_->CreateSessionOptions(&options), error) &&
        check(api_->SetIntraOpNumThreads(options, std::max(1, threads)), error) &&
        check(api_->SetInterOpNumThreads(options, 1), error) &&
        check(api_->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL), error) &&
        // Idle pool threads sleep instead of spinning: the audio thread needs the cores.
        check(api_->AddSessionConfigEntry(options, "session.intra_op.allow_spinning", "0"),
              error) &&
        check(api_->CreateSessionFromArray(env_, bytes, size, options, &session_), error) &&
        check(api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory_), error);
    if (options) {
      api_->ReleaseSessionOptions(options);
    }
    if (!ok) {
      release();
    }
    return ok;
  }

  bool ready() const { return session_ != nullptr; }

  // Beat and downbeat logits for every frame of a (frames x 128) log-mel
  // spectrogram. Safe to call from several threads at once.
  bool predict(const float* spect, int frames, std::vector<float>& beat,
               std::vector<float>& downbeat, std::string& error) {
    if (!session_ || !spect || frames < 1) {
      error = "model not loaded";
      return false;
    }
    beat.assign((size_t)frames, -1000.0f);
    downbeat.assign((size_t)frames, -1000.0f);
    const std::vector<int> starts = chunkStarts(frames);
    std::vector<float> input;
    std::vector<float> outBeat;
    std::vector<float> outDown;
    // Last chunk first, so an earlier chunk overwrites where they overlap.
    for (size_t c = starts.size(); c-- > 0;) {
      const int s = starts[c];
      const int a = std::max(s, 0);
      const int b = std::min(s + kChunk, frames);
      const int left = std::max(0, -s);
      const int right = std::max(0, std::min(kBorder, s + kChunk - frames));
      const int len = left + (b - a) + right;
      input.assign((size_t)len * kBands, 0.0f);
      std::copy(spect + (size_t)a * kBands, spect + (size_t)b * kBands,
                input.begin() + (std::ptrdiff_t)((size_t)left * kBands));
      outBeat.assign((size_t)len, 0.0f);
      outDown.assign((size_t)len, 0.0f);
      if (!run(input, len, outBeat.data(), outDown.data(), error)) {
        return false;
      }
      for (int j = kBorder; j < len - kBorder; ++j) {
        const int dst = s + j;
        if (dst >= 0 && dst < frames) {
          beat[(size_t)dst] = outBeat[(size_t)j];
          downbeat[(size_t)dst] = outDown[(size_t)j];
        }
      }
    }
    return true;
  }

 private:
  bool check(OrtStatus* status, std::string& error) {
    if (!status) {
      return true;
    }
    const char* msg = api_->GetErrorMessage(status);
    error = msg ? msg : "ONNX Runtime error";
    api_->ReleaseStatus(status);
    return false;
  }

  bool run(std::vector<float>& input, int frames, float* beat, float* downbeat,
           std::string& error) {
    const int64_t shape[3] = {1, frames, kBands};
    OrtValue* in = nullptr;
    if (!check(api_->CreateTensorWithDataAsOrtValue(memory_, input.data(),
                                                    input.size() * sizeof(float), shape, 3,
                                                    ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in),
               error)) {
      return false;
    }
    const char* inNames[] = {"spect"};
    const char* outNames[] = {"beat", "downbeat"};
    OrtValue* outs[2] = {nullptr, nullptr};
    bool ok = check(api_->Run(session_, nullptr, inNames, &in, 1, outNames, 2, outs), error);
    for (int o = 0; ok && o < 2; ++o) {
      float* data = nullptr;
      ok = check(api_->GetTensorMutableData(outs[o], reinterpret_cast<void**>(&data)), error);
      if (ok) {
        std::copy(data, data + frames, o == 0 ? beat : downbeat);
      }
    }
    for (OrtValue* v : outs) {
      if (v) {
        api_->ReleaseValue(v);
      }
    }
    api_->ReleaseValue(in);
    return ok;
  }

  void release() {
    if (api_) {
      if (memory_) api_->ReleaseMemoryInfo(memory_);
      if (session_) api_->ReleaseSession(session_);
      if (env_) api_->ReleaseEnv(env_);
    }
    memory_ = nullptr;
    session_ = nullptr;
    env_ = nullptr;
    api_ = nullptr;
    if (lib_) {
      dlclose(lib_);
      lib_ = nullptr;
    }
  }

  void* lib_ = nullptr;
  const OrtApi* api_ = nullptr;
  OrtEnv* env_ = nullptr;
  OrtSession* session_ = nullptr;
  OrtMemoryInfo* memory_ = nullptr;
};

} // namespace beat_model
