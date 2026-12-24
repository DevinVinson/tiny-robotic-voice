# Headless benchmark. Keep its driver out of normal builds.
.PHONY: bench
bench: $(BUILD_DIR)/trv-bench

-include $(BUILD_DIR)/tools/bench/driver.d
$(BUILD_DIR)/trv-bench: $(BUILD_DIR)/tools/bench/driver.o $(ENGINE_OBJECTS) \
	$(BUILD_DIR)/src/voice_settings.o $(BUILD_DIR)/third_party/yyjson/yyjson.o | flite
	$(CXX) $(CXXFLAGS) $^ $(FLITE_LIBS) $(PLATFORM_LIBS) -o $@
