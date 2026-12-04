# SideDeck native engine (Android: android/app/src/main/cpp/CMakeLists.txt,
# iOS: native/CMakeLists.txt via ios/engine/build_engine.sh).
cmake_minimum_required(VERSION 3.22.1)
project(dj_engine_sources LANGUAGES C CXX)
message(STATUS "Engine sources live here; Android builds through app/src/main/cpp.")

# Host unit tests for the engine's pure helpers. Not part of the app builds.
#   cmake -S native/engine -B build/native-tests && cmake --build build/native-tests
#   ctest --test-dir build/native-tests --output-on-failure
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()
add_executable(quantize_test test/quantize_test.cpp)
target_include_directories(quantize_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME quantize COMMAND quantize_test)
add_executable(onair_test test/onair_test.cpp)
target_include_directories(onair_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME onair COMMAND onair_test)
add_executable(wave_scan_test test/wave_scan_test.cpp)
target_include_directories(wave_scan_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME wave_scan COMMAND wave_scan_test)

# The Android analyzer's pieces: log-mel front end and resampler, beat grid
# fit, libKeyFinder on qm-dsp's FFT, and the Beat This! model end to end. The
# last needs a desktop ONNX Runtime (SIDEDECK_ORT_LIB=/path/libonnxruntime.so)
# and reports a skip without one.
get_filename_component(SIDEDECK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${SIDEDECK_ROOT}/third_party/qm-dsp" qm-dsp-build)
include("${SIDEDECK_ROOT}/third_party/libkeyfinder.cmake")
find_package(Threads REQUIRED)

add_executable(mel_frontend_test test/mel_frontend_test.cpp)
target_include_directories(mel_frontend_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mel_frontend_test PRIVATE qm_dsp)
add_test(NAME mel_frontend COMMAND mel_frontend_test)

add_executable(beat_grid_test test/beat_grid_test.cpp)
target_include_directories(beat_grid_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME beat_grid COMMAND beat_grid_test)

add_executable(key_finder_test test/key_finder_test.cpp)
target_include_directories(key_finder_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(key_finder_test PRIVATE keyfinder)
add_test(NAME key_finder COMMAND key_finder_test)

add_executable(beat_model_test test/beat_model_test.cpp)
target_include_directories(beat_model_test PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${SIDEDECK_ROOT}/third_party/onnxruntime/include"
)
target_compile_definitions(beat_model_test PRIVATE
  SIDEDECK_MODEL_PATH="${SIDEDECK_ROOT}/assets/models/beat_this_small.onnx")
target_link_libraries(beat_model_test PRIVATE keyfinder qm_dsp ${CMAKE_DL_LIBS} Threads::Threads)
add_test(NAME beat_model COMMAND beat_model_test)
