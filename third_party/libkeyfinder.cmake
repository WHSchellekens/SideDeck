# libKeyFinder (GPL-3.0-or-later) for the Android analyzer's key detection,
# with its FFT on qm-dsp (src/fftadapter_qm.cpp) instead of FFTW.
# Needs the qm_dsp target. Shared by the Android build and the host tests.
set(KEYFINDER_SRC "${CMAKE_CURRENT_LIST_DIR}/libkeyfinder/src")
add_library(keyfinder STATIC
  "${KEYFINDER_SRC}/audiodata.cpp"
  "${KEYFINDER_SRC}/chromagram.cpp"
  "${KEYFINDER_SRC}/chromatransform.cpp"
  "${KEYFINDER_SRC}/chromatransformfactory.cpp"
  "${KEYFINDER_SRC}/constants.cpp"
  "${KEYFINDER_SRC}/fftadapter_qm.cpp"
  "${KEYFINDER_SRC}/keyclassifier.cpp"
  "${KEYFINDER_SRC}/keyfinder.cpp"
  "${KEYFINDER_SRC}/lowpassfilter.cpp"
  "${KEYFINDER_SRC}/lowpassfilterfactory.cpp"
  "${KEYFINDER_SRC}/spectrumanalyser.cpp"
  "${KEYFINDER_SRC}/temporalwindowfactory.cpp"
  "${KEYFINDER_SRC}/toneprofiles.cpp"
  "${KEYFINDER_SRC}/windowfunctions.cpp"
  "${KEYFINDER_SRC}/workspace.cpp"
)
target_include_directories(keyfinder PUBLIC "${KEYFINDER_SRC}")
target_link_libraries(keyfinder PUBLIC qm_dsp)
target_compile_options(keyfinder PRIVATE -fexceptions)
target_compile_features(keyfinder PUBLIC cxx_std_17)
set_target_properties(keyfinder PROPERTIES POSITION_INDEPENDENT_CODE ON)
