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
$(TARGET): main.cu include/config.hpp include/scene.hpp include/model.hpp include/output.hpp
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
