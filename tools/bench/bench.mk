# Headless benchmark. Keep its driver out of normal builds.
.PHONY: bench
bench: $(BUILD_DIR)/trv-bench

-include $(BUILD_DIR)/tools/bench/driver.d
$(BUILD_DIR)/trv-bench: $(BUILD_DIR)/tools/bench/driver.o $(BUILD_DIR)/src/flite_engine.o \
	$(BUILD_DIR)/src/audio_processing.o $(BUILD_DIR)/src/text_normalizer.o \
	$(BUILD_DIR)/src/voice_settings.o $(BUILD_DIR)/third_party/yyjson/yyjson.o | flite
	$(CXX) $(CXXFLAGS) $^ $(FLITE_LIBS) -o $@
