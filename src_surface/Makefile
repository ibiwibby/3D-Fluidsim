NVCC ?= nvcc
CXX ?= c++
CUDA_ARCH ?= sm_80
DEBUG ?= 0
BUILD := build/$(CUDA_ARCH)/debug-$(DEBUG)
TARGET := $(BUILD)/surface
FLAGS := -std=c++17 -arch=$(CUDA_ARCH) -Iinclude -Xcompiler=-Wall,-Wextra
ifeq ($(DEBUG),1)
FLAGS += -O0 -g -G
else
FLAGS += -O2 -lineinfo
endif
STEPS ?= 1000
OUTPUT_EVERY ?= 20
OUTPUT ?= ../results/surface
.PHONY: all run tank check host-check dam-regression memcheck clean
all: $(TARGET)
$(TARGET): main.cu include/config.hpp include/scene.hpp include/model.hpp include/output.hpp include/benchmark.hpp
	@mkdir -p $(BUILD)
	$(NVCC) $(FLAGS) main.cu -o $@
run: $(TARGET)
	./$(TARGET) --dam --steps $(STEPS) --output-every $(OUTPUT_EVERY) --output "$(OUTPUT)"
tank: $(TARGET)
	./$(TARGET) --tank --steps $(STEPS) --output-every $(OUTPUT_EVERY) --output "$(OUTPUT)"
check: $(TARGET)
	./$(TARGET) --check
memcheck: $(TARGET)
	compute-sanitizer --tool memcheck --error-exitcode 1 ./$(TARGET) --check
host-check:
	@mkdir -p build/host
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Iinclude tests/host_checks.cpp -o build/host/check
	./build/host/check
	python3 tests/check_vti.py build/host/sample.vti
clean:
	rm -rf build

# CPU execution of the shared numerical stages; not a GPU benchmark.
dam-regression:
	@mkdir -p build/host
	$(CXX) -std=c++17 -O3 -Iinclude tests/dam_regression.cpp -o build/host/dam_regression
	./build/host/dam_regression

# Final-demo scenes. Output paths are relative to src_surface; use new/empty folders.
DEMO_FLAGS := --slip-walls --reconstruct-wall-gas --move-droplets \
 --allow-one-spray-cell --repair-spray-fill --repair-connected-fill \
 --merge-wall-spray --wall-spray-grace 512 --tau .534369317712
SLOSH_STEPS ?= 16000
SLOSH_OUTPUT_EVERY ?= 80
SLOSH_OUTPUT ?= ../results/demo_slosh
BENCHMARK_DIR ?= ../benchmarks
COLLISION_STEPS ?= 16000
COLLISION_OUTPUT_EVERY ?= 60
COLLISION_OUTPUT ?= ../results/demo_collision_offset
WATERFALL_STEPS ?= 172000
WATERFALL_OUTPUT_EVERY ?= 200
# Default input directory for final demo/regenerate_html.sh.
WATERFALL_OUTPUT ?= ../results/waterfall_refined_dense
WATERFALL_MACH_LIMIT ?= 0.1
WATERFALL_ALLOW_HIGH_MACH ?= 0

.PHONY: demo-slosh demo-collision-offset demo-waterfall demo-help
demo-slosh: $(TARGET)
	./$(TARGET) --dam --size 32 --length 64 --fill-height 24 --side-gap 2 $(DEMO_FLAGS) --gravity -2e-5 --steps $(SLOSH_STEPS) --output-every $(SLOSH_OUTPUT_EVERY) --output "$(SLOSH_OUTPUT)" --benchmark-dir "$(BENCHMARK_DIR)"
demo-collision-offset: $(TARGET)
	./$(TARGET) --collision --collision-offset 7 --size 56 --length 112 --height 60 --fill-height 24 --side-gap 13 $(DEMO_FLAGS) --gravity -1.65e-5 --steps $(COLLISION_STEPS) --output-every $(COLLISION_OUTPUT_EVERY) --surface-only --output "$(COLLISION_OUTPUT)"
# Fresh run to the final replay's last accepted timestep, without requiring checkpoints.
# Uniform sampling differs from the historical replay's stitched sampling schedule.
demo-waterfall: $(TARGET)
	./$(TARGET) --waterfall --pillar --pillar-gap 49 --size 128 --length 256 --ledge-length 68 --ledge-drop 4 --fill-height 48 --side-gap 6 $(filter-out --allow-one-spray-cell,$(DEMO_FLAGS)) --allow-spray-clusters --gravity -3.5e-6 --mach-limit $(WATERFALL_MACH_LIMIT) $(if $(filter 1,$(WATERFALL_ALLOW_HIGH_MACH)),--allow-high-mach) --steps $(WATERFALL_STEPS) --output-every $(WATERFALL_OUTPUT_EVERY) --surface-only --output "$(WATERFALL_OUTPUT)"
demo-help:
	@echo "Run from inside src_surface/: make <target> CUDA_ARCH=sm_80"
	@echo "demo-slosh: 64x32x32, 16000 steps, save every 80"
	@echo "demo-collision-offset: 112x56x60, 16000 steps, save every 60"
	@echo "demo-waterfall: 256x128x128, 172000 steps, save every 200"
	@echo "Waterfall output: $(WATERFALL_OUTPUT) (must be absent or empty)."
	@echo "Waterfall Mach cutoff: $(WATERFALL_MACH_LIMIT) (override with WATERFALL_MACH_LIMIT)."
	@echo "Set WATERFALL_ALLOW_HIGH_MACH=1 to use a cutoff above 0.18."
	@echo "Override SLOSH_*, COLLISION_*, or WATERFALL_*: STEPS, OUTPUT_EVERY, OUTPUT."
