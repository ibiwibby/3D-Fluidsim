CXX ?= c++
DEBUG ?= 0
BUILD := build/debug-$(DEBUG)
TARGET := $(BUILD)/surface_cpu
THREADED_TARGET := $(BUILD)/surface_cpu_threaded
OPENMP_FLAGS ?= -fopenmp
CPPFLAGS += -I../src_surface/include
CXXFLAGS += -std=c++17 -Wall -Wextra
ifeq ($(DEBUG),1)
CXXFLAGS += -O0 -g
else
CXXFLAGS += -O3
endif
STEPS ?= 16000
OUTPUT_EVERY ?= 80
OUTPUT ?= ../results/dam_break_cpu
BENCHMARK_DIR ?= ../benchmarks
THREADS ?= 4
THREADED_OUTPUT ?= ../results/dam_break_cpu_threaded
.PHONY: all run threaded run-threaded check clean
all: $(TARGET)
SOURCES := main.cpp serial_runtime.hpp ../src_surface/include/config.hpp ../src_surface/include/scene.hpp ../src_surface/include/model.hpp ../src_surface/include/output.hpp ../src_surface/include/benchmark.hpp
$(TARGET): $(SOURCES)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) main.cpp -o $@
threaded: $(THREADED_TARGET)
$(THREADED_TARGET): $(SOURCES)
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(OPENMP_FLAGS) main.cpp -o $@
run-threaded: $(THREADED_TARGET)
	./$(THREADED_TARGET) --dam --threads $(THREADS) --steps $(STEPS) --output-every $(OUTPUT_EVERY) --output "$(THREADED_OUTPUT)" --benchmark-dir "$(BENCHMARK_DIR)"
run: $(TARGET)
	./$(TARGET) --dam --steps $(STEPS) --output-every $(OUTPUT_EVERY) --output "$(OUTPUT)" --benchmark-dir "$(BENCHMARK_DIR)"
check: $(TARGET)
	./$(TARGET) --check
clean:
	rm -rf build

.PHONY: shared-check
shared-check:
	@mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/shared_stages.cpp -o $(BUILD)/shared_check
	./$(BUILD)/shared_check
