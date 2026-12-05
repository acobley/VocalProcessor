#!/bin/sh
# Build and run the SDK-free DSP tests. No VST3 SDK, no Xcode project:
# the DSP, the parameter table and the presets compile on their own.
set -e
cd "$(dirname "$0")/.."
OUT="${TMPDIR:-/tmp}/vocalprocessor-tests"
c++ -std=c++17 -O2 -Wall -Wextra -Isource -DVP_SOURCE_DIR="\"$PWD\"" \
	source/VocalProcessorDsp.cpp source/VocalProcessorParams.cpp \
	source/VocalProcessorPresets.cpp source/SpeechVocoder.cpp \
	source/VoiceDetector.cpp source/SpeakerIr.cpp tests/DspTests.cpp -o "$OUT"
"$OUT"
