CXX ?= clang++
CC ?= clang
AR ?= ar

.DEFAULT_GOAL := all

BUILD_DIR := build
VOICE ?= all
ifeq ($(VOICE),all)
FLITE_VOICES := slt rms kal16
else
ifneq ($(words $(VOICE)),1)
$(error VOICE must be all, slt, rms, kal16, or kal)
endif
ifeq ($(filter slt rms kal16 kal,$(VOICE)),)
$(error VOICE must be all, slt, rms, kal16, or kal)
endif
# Never reuse objects compiled with a different default or set of linked voices.
override BUILD_DIR := $(BUILD_DIR)/$(VOICE)
FLITE_VOICES := $(VOICE)
endif
FLITE_DIR := third_party/flite
FLITE_LIB_DIR = $(firstword $(wildcard $(FLITE_DIR)/build/*/lib))

CPPFLAGS := -Iinclude -Ithird_party/yyjson -Ithird_party/miniaudio -I$(FLITE_DIR)/include \
	-isystem third_party/onnxruntime/include
ifneq ($(VOICE),all)
CPPFLAGS += -DTRV_SINGLE_VOICE='"$(VOICE)"'
endif
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread
CFLAGS := -O2 -Wall -Wextra
FLITE_LIBS = -L$(FLITE_LIB_DIR) $(addprefix -lflite_cmu_us_,$(FLITE_VOICES)) \
	-lflite_usenglish -lflite_cmulex -lflite
LDLIBS = $(FLITE_LIBS) $(PLATFORM_LIBS)
ifeq ($(shell uname -s),Darwin)
PLATFORM_LIBS := \
	-framework CoreAudio -framework AudioToolbox -framework CoreFoundation -framework AVFoundation
else
PLATFORM_LIBS := -ldl -lm
endif

TRV_CPP := src/main.cpp src/chunker.cpp src/protocol.cpp src/flite_engine.cpp \
	src/miniaudio_output.cpp src/streaming_runtime.cpp src/voice_settings.cpp \
	src/audio_processing.cpp src/text_normalizer.cpp \
	src/voice_catalog.cpp src/voice_installer.cpp src/voice_engine.cpp src/phonemizer.cpp \
	src/onnx_voice.cpp
TRV_OBJECTS := $(TRV_CPP:%.cpp=$(BUILD_DIR)/%.o) \
	$(BUILD_DIR)/src/miniaudio_impl.o $(BUILD_DIR)/third_party/yyjson/yyjson.o
TRV_DEPFILES := $(TRV_CPP:%.cpp=$(BUILD_DIR)/%.d)

-include $(TRV_DEPFILES)

.PHONY: all clean test flite

all: $(BUILD_DIR)/trv

$(BUILD_DIR)/trv: flite $(TRV_OBJECTS)
	$(CXX) $(CXXFLAGS) $(TRV_OBJECTS) $(LDLIBS) -o $@

flite: $(FLITE_DIR)/config/config
	$(MAKE) -C $(FLITE_DIR) -j4 HOST_ONLY_DIRS= VOXES="$(addprefix cmu_us_,$(FLITE_VOICES))"

$(FLITE_DIR)/config/config:
	cd $(FLITE_DIR) && ./configure --with-audio=none --with-langvox=ben

$(BUILD_DIR)/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/src/miniaudio_impl.o: src/miniaudio_impl.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/third_party/yyjson/yyjson.o: third_party/yyjson/yyjson.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

TEST_COMMON := $(BUILD_DIR)/src/chunker.o $(BUILD_DIR)/src/protocol.o \
	$(BUILD_DIR)/src/voice_settings.o $(BUILD_DIR)/src/voice_catalog.o \
	$(BUILD_DIR)/src/audio_processing.o \
	$(BUILD_DIR)/src/text_normalizer.o $(BUILD_DIR)/third_party/yyjson/yyjson.o

$(BUILD_DIR)/tests/test_core: tests/test_core.cpp $(TEST_COMMON)
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@

$(BUILD_DIR)/tests/test_runtime: tests/test_runtime.cpp src/playback_queue.h $(BUILD_DIR)/src/chunker.o \
	$(BUILD_DIR)/src/protocol.o $(BUILD_DIR)/src/streaming_runtime.o \
	$(BUILD_DIR)/src/voice_settings.o $(BUILD_DIR)/src/voice_catalog.o \
	$(BUILD_DIR)/src/audio_processing.o \
	$(BUILD_DIR)/src/text_normalizer.o $(BUILD_DIR)/third_party/yyjson/yyjson.o
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(filter %.cpp %.o,$^) -o $@

$(BUILD_DIR)/tests/test_flite: tests/test_flite.cpp $(BUILD_DIR)/src/flite_engine.o \
	$(BUILD_DIR)/src/audio_processing.o $(BUILD_DIR)/src/text_normalizer.o | flite
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(FLITE_LIBS) -o $@

ENGINE_OBJECTS := $(BUILD_DIR)/src/flite_engine.o $(BUILD_DIR)/src/voice_engine.o \
	$(BUILD_DIR)/src/phonemizer.o $(BUILD_DIR)/src/onnx_voice.o $(BUILD_DIR)/src/voice_catalog.o \
	$(BUILD_DIR)/src/audio_processing.o $(BUILD_DIR)/src/text_normalizer.o

$(BUILD_DIR)/tests/test_voices: tests/test_voices.cpp $(ENGINE_OBJECTS) \
	$(BUILD_DIR)/src/voice_installer.o $(BUILD_DIR)/src/voice_settings.o \
	$(BUILD_DIR)/third_party/yyjson/yyjson.o | flite
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(FLITE_LIBS) $(PLATFORM_LIBS) -o $@

$(BUILD_DIR)/tests/test_playback: tests/test_playback.cpp src/playback_queue.h include/trv/audio.h
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

test: flite $(BUILD_DIR)/tests/test_playback $(BUILD_DIR)/tests/test_core $(BUILD_DIR)/tests/test_runtime $(BUILD_DIR)/tests/test_flite $(BUILD_DIR)/tests/test_voices
	$(BUILD_DIR)/tests/test_playback
	$(BUILD_DIR)/tests/test_core
	$(BUILD_DIR)/tests/test_runtime
	$(BUILD_DIR)/tests/test_flite
	$(BUILD_DIR)/tests/test_voices

clean:
	$(MAKE) -C $(FLITE_DIR) clean || true
	rm -rf $(BUILD_DIR)

include tools/bench/bench.mk
