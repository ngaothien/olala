# ==============================================================================
# Olala — Local LLM Platform
# ==============================================================================
# Usage:
#   make              Build release binary
#   make debug        Build with debug symbols
#   make metal        Build with Metal GPU (macOS)
#   make cuda         Build with CUDA GPU (Linux/Windows)
#   make test         Run tests
#   make clean        Clean build artifacts
#   make install      Install to /usr/local/bin
# ==============================================================================

# Project
PROJECT    := olala
VERSION    := 0.1.0
BUILD_DIR  := build
BIN        := $(BUILD_DIR)/$(PROJECT)

# Detect OS
UNAME_S := $(shell uname -s)
UNAME_M := $(shell uname -m)

# Detect cmake (including homebrew)
CMAKE := $(shell which cmake 2>/dev/null)
ifeq ($(CMAKE),)
CMAKE := $(shell ls /opt/homebrew/bin/cmake 2>/dev/null)
endif
ifeq ($(CMAKE),)
CMAKE := cmake
endif
ifeq ($(wildcard $(CMAKE)),)
CMAKE := $(shell ls /usr/local/bin/cmake 2>/dev/null || echo cmake)
endif

# Compilers
CC  ?= cc
CXX ?= c++

# Flags
CFLAGS_BASE   := -std=c17 -Wall -Wextra -Wpedantic -Wno-unused-parameter
CXXFLAGS_BASE := -std=c++17 -Wall -Wextra -Wpedantic -Wno-unused-parameter
CFLAGS_REL    := -O3 -DNDEBUG
CFLAGS_DBG    := -O0 -g -DDEBUG
LDFLAGS       :=

# Version info
CFLAGS_BASE += -DOLALA_VERSION=\"$(VERSION)\"
CFLAGS_BASE += -DOLALA_BUILD_DATE=\"$(shell date -u +%Y-%m-%dT%H:%M:%SZ)\"

# Include paths
INCLUDES := -Iinclude -Isrc -Illama.cpp/include -Illama.cpp/ggml/include -Illama.cpp/common -Illama.cpp/tools/mtmd

# ==============================================================================
# llama.cpp as static library
# ==============================================================================
LLAMA_DIR     := llama.cpp
LLAMA_BUILD   := $(LLAMA_DIR)/build
LLAMA_LIB     := $(LLAMA_BUILD)/src/libllama.a
COMMON_LIB    := $(LLAMA_BUILD)/common/libcommon.a

# ggml is split into multiple static libs
GGML_LIBS     := $(LLAMA_BUILD)/ggml/src/libggml.a \
                 $(LLAMA_BUILD)/ggml/src/libggml-base.a \
                 $(LLAMA_BUILD)/ggml/src/libggml-cpu.a

# Add GPU-specific ggml libs if they exist
GGML_METAL    := $(wildcard $(LLAMA_BUILD)/ggml/src/ggml-metal/libggml-metal.a)
GGML_BLAS     := $(wildcard $(LLAMA_BUILD)/ggml/src/ggml-blas/libggml-blas.a)
GGML_LIBS     += $(GGML_METAL) $(GGML_BLAS)

LLAMA_CMAKE_FLAGS := -DCMAKE_BUILD_TYPE=Release \
                     -DBUILD_SHARED_LIBS=OFF \
                     -DLLAMA_BUILD_TESTS=OFF \
                     -DLLAMA_BUILD_EXAMPLES=OFF \
                     -DLLAMA_BUILD_SERVER=OFF

# ==============================================================================
# Platform-specific settings
# ==============================================================================
ifeq ($(UNAME_S),Darwin)
    # macOS
    LDFLAGS += -framework Foundation -framework Accelerate -framework Metal -framework MetalKit
    LDFLAGS += -lc++
    CFLAGS_BASE += -DOLALA_PLATFORM_MACOS

    ifeq ($(UNAME_M),arm64)
        CFLAGS_BASE += -DOLALA_ARCH_ARM64
    endif
else ifeq ($(UNAME_S),Linux)
    LDFLAGS += -lm -lpthread -ldl -lstdc++
    CFLAGS_BASE += -DOLALA_PLATFORM_LINUX
else
    # Windows (MinGW)
    LDFLAGS += -lws2_32 -lstdc++
    CFLAGS_BASE += -DOLALA_PLATFORM_WINDOWS
    BIN := $(BUILD_DIR)/$(PROJECT).exe
endif

# ==============================================================================
# Source files
# ==============================================================================
SRCS_C := src/main.c \
          src/cli/cli.c \
          src/cli/cmd_run.c \
          src/cli/cmd_serve.c \
          src/cli/cmd_pull.c \
          src/cli/cmd_list.c \
          src/cli/cmd_info.c \
          src/cli/cmd_rm.c \
          src/cli/cmd_embed.c \
          src/cli/cmd_lora.c \
          src/cli/cmd_bench.c \
          src/cli/cmd_search.c \
          src/cli/cmd_update.c \
          src/api/server.c \
          src/api/handlers.c \
          src/core/config.c \
          src/core/log.c \
          src/core/model_manager.c \
          src/core/threadpool.c \
          src/backend/backend_llama.c \
          src/registry/registry.c \
          src/rag/vector_store.c \
          src/rag/chunker.c \
          src/rag/rag.c \
          src/tools/tool_call.c \
          src/util/strings.c \
          src/util/platform.c \
          src/util/json.c \
          src/util/progress.c \
          src/util/http_client.c

OBJS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRCS_C))

# ==============================================================================
# Targets
# ==============================================================================
.PHONY: all debug metal cuda clean test install uninstall help llama

all: CFLAGS = $(CFLAGS_BASE) $(CFLAGS_REL)
all: llama $(BIN)
	@echo ""
	@echo "  ✓ $(PROJECT) v$(VERSION) built successfully"
	@echo "  → $(BIN)"
	@echo ""

debug: CFLAGS = $(CFLAGS_BASE) $(CFLAGS_DBG)
debug: llama $(BIN)
	@echo "  ✓ $(PROJECT) v$(VERSION) debug build ready"

metal: LLAMA_CMAKE_FLAGS += -DGGML_METAL=ON
metal: CFLAGS_BASE += -DOLALA_GPU_METAL
metal: LDFLAGS += -framework Metal -framework MetalKit
metal: all

cuda: LLAMA_CMAKE_FLAGS += -DGGML_CUDA=ON
cuda: CFLAGS_BASE += -DOLALA_GPU_CUDA
cuda: all

# Build llama.cpp as static library
llama:
	@echo "  Building llama.cpp (cmake=$(CMAKE))..."
	@mkdir -p $(LLAMA_BUILD)
	@cd $(LLAMA_BUILD) && $(CMAKE) .. $(LLAMA_CMAKE_FLAGS) -Wno-dev 2>&1 | tail -1
	@cd $(LLAMA_BUILD) && $(CMAKE) --build . --config Release -j$(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4) 2>&1 | tail -5
	@echo "  ✓ llama.cpp built"

# Link
$(BIN): $(OBJS)
	@echo "  Linking $(PROJECT)..."
	@mkdir -p $(dir $@)
	$(CC) $(OBJS) $(LLAMA_LIB) $(COMMON_LIB) $(GGML_LIBS) $(LLAMA_BUILD)/tools/mtmd/libmtmd.a $(LDFLAGS) -o $@

# Compile C sources
$(BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

# Clean
clean:
	rm -rf $(BUILD_DIR)
	@echo "  ✓ Clean"

clean-all: clean
	rm -rf $(LLAMA_BUILD)
	@echo "  ✓ Clean all (including llama.cpp build)"

# Test
TEST_SRCS := tests/test_runner.c \
             src/util/json.c \
             src/util/strings.c \
             src/util/platform.c \
             src/registry/registry.c \
             src/tools/tool_call.c \
             src/core/log.c \
             src/core/config.c

test:
	@echo "  Building tests..."
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS_BASE) $(CFLAGS_DBG) $(INCLUDES) $(TEST_SRCS) -lpthread -o $(BUILD_DIR)/test_runner
	@echo "  Running tests..."
	@$(BUILD_DIR)/test_runner

# Generate compile_commands.json for IDE support (clangd, etc.)
compile_commands:
	@echo "  Generating compile_commands.json..."
	@echo "[" > compile_commands.json
	@i=0; for f in $(SRCS_C); do \
		if [ $$i -ne 0 ]; then echo ","; fi >> compile_commands.json; \
		echo "  {\"directory\":\"$(CURDIR)\",\"command\":\"$(CC) $(CFLAGS_BASE) $(INCLUDES) -c $$f\",\"file\":\"$$f\"}" >> compile_commands.json; \
		i=$$((i+1)); \
	done
	@echo "]" >> compile_commands.json
	@echo "  ✓ compile_commands.json generated"

# Install
install: all
	install -m 755 $(BIN) /usr/local/bin/$(PROJECT)
	@echo "  ✓ Installed to /usr/local/bin/$(PROJECT)"

uninstall:
	rm -f /usr/local/bin/$(PROJECT)
	@echo "  ✓ Uninstalled"

# Help
help:
	@echo "Olala Build System"
	@echo "========================"
	@echo "  make              Build release binary"
	@echo "  make debug        Build with debug symbols"
	@echo "  make metal        Build with Metal GPU (macOS)"
	@echo "  make cuda         Build with CUDA GPU"
	@echo "  make test         Run tests"
	@echo "  make clean        Clean olala build"
	@echo "  make clean-all    Clean everything (including llama.cpp)"
	@echo "  make install      Install to /usr/local/bin"
	@echo "  make help         Show this help"
