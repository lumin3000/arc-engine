# service-messages — multi-threaded jtask message serialization, memory limit, and protocol testbed.
# Deliberately excludes graphics_bindings.c, splat, ozz, noise, and colony scripts.

ENGINE_ROOT := ../..
ENGINE_SRC  := $(ENGINE_ROOT)/src
ENGINE_EXT  := $(ENGINE_ROOT)/external

SHELL := /bin/bash
UNAME_S := $(shell uname -s)
ifneq ($(UNAME_S),Darwin)
$(error service-messages currently targets macOS headless host)
endif

SANITIZE ?= none
ifeq ($(SANITIZE),none)
VARIANT_DIR := checked
SAN_FLAGS   :=
else ifeq ($(SANITIZE),ubsan)
VARIANT_DIR := ubsan
SAN_FLAGS   := -fsanitize=undefined -fno-omit-frame-pointer
else ifeq ($(SANITIZE),address)
VARIANT_DIR := asan
SAN_FLAGS   := -fsanitize=address -fno-omit-frame-pointer
else ifeq ($(SANITIZE),thread)
VARIANT_DIR := tsan
SAN_FLAGS   := -fsanitize=thread
else
$(error Unsupported SANITIZE=$(SANITIZE); expected none, ubsan, address, or thread)
endif

ROOT_BUILD   := build
SHADER_STAGE := $(ROOT_BUILD)/shader_gen
BUNDLE_DIR   := $(ROOT_BUILD)/bundle_out
BUNDLE       := $(BUNDLE_DIR)/game_service.js
SERVICES_OUT := $(ROOT_BUILD)/services
LOG_DIR      := $(ROOT_BUILD)/logs

BUILD_DIR    := $(ROOT_BUILD)/$(VARIANT_DIR)
OBJ_DIR      := $(BUILD_DIR)/obj
WORKDIR      := $(BUILD_DIR)/workdir
JTASK_BUILD  := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB    := $(JTASK_BUILD)/lib/libjtask.a
TARGET       := $(BUILD_DIR)/service_messages
SOKOL_SHDC   ?= sokol-shdc

CC  := clang
CXX := clang++

HEADLESS_FLAGS := -DSOKOL_DUMMY_BACKEND -DARC_HEADLESS -DSOKOL_IMGUI_NO_SOKOL_APP \
                  -DMA_ENABLE_ONLY_SPECIFIC_BACKENDS -DMA_ENABLE_NULL

COMMON_INCLUDES := -I$(SHADER_STAGE) -Isrc -I$(ENGINE_SRC) \
                   -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/stb \
                   -I$(ENGINE_EXT)/jtask/src -I$(ENGINE_EXT)/quickjs \
                   -I$(ENGINE_EXT)/jtask/compat -I$(ENGINE_EXT)/ltask/src \
                   -I$(ENGINE_EXT)/cimgui -I$(ENGINE_EXT)/cimgui/imgui

CFLAGS   := -std=c11 -Wall -Wextra -O2 -g -Wno-unused-parameter -Wno-missing-field-initializers \
            $(SAN_FLAGS) $(HEADLESS_FLAGS) $(COMMON_INCLUDES)
CXXFLAGS := -std=c++11 -O2 -g -Wno-unused-parameter $(SAN_FLAGS) $(HEADLESS_FLAGS) $(COMMON_INCLUDES)
LDFLAGS  := -lpthread -lm $(SAN_FLAGS)

ENGINE_C_SOURCES := \
    $(ENGINE_SRC)/bedrock/engine_main.c \
    $(ENGINE_SRC)/bedrock/engine_headless.c \
    $(ENGINE_SRC)/bedrock/engine_asset.c \
    $(ENGINE_SRC)/bedrock/helpers.c \
    $(ENGINE_SRC)/bedrock/platform_path.c \
    $(ENGINE_SRC)/bedrock/stdin_reader.c \
    $(ENGINE_SRC)/bedrock/js_runtime.c \
    $(ENGINE_SRC)/bedrock/input/input.c \
    $(ENGINE_SRC)/bedrock/sound/sound_miniaudio.c \
    $(ENGINE_SRC)/bedrock/sound/miniaudio_impl.c \
    $(ENGINE_SRC)/bedrock/utils/utils.c \
    $(ENGINE_SRC)/bedrock/utils/shape.c \
    $(ENGINE_SRC)/bedrock/utils/dynstruct.c \
    $(ENGINE_SRC)/bedrock/bridge/command_buffer.c \
    $(ENGINE_SRC)/bedrock/gfx/camera.c \
    $(ENGINE_SRC)/bedrock/gfx/draw.c \
    $(ENGINE_SRC)/bedrock/gfx/sprite_batch.c \
    $(ENGINE_SRC)/bedrock/gfx/font_manager.c \
    $(ENGINE_SRC)/bedrock/gfx/graphics.c \
    $(ENGINE_SRC)/bedrock/gfx/material.c \
    $(ENGINE_SRC)/bedrock/gfx/mesh.c \
    $(ENGINE_SRC)/bedrock/gfx/pipeline_cache.c \
    $(ENGINE_SRC)/bedrock/gfx/render.c \
    $(ENGINE_SRC)/bedrock/gfx/render_diagnostics.c \
    $(ENGINE_SRC)/bedrock/gfx/sdf_text_pipeline.c \
    $(ENGINE_SRC)/bedrock/gfx/text.c \
    $(ENGINE_SRC)/bindings/diag_bindings.c \
    $(ENGINE_SRC)/bindings/engine_bindings.c \
    $(ENGINE_SRC)/bindings/loader_buffer.c \
    $(ENGINE_SRC)/types.c

ENGINE_C_OBJS := $(patsubst $(ENGINE_SRC)/%.c,$(OBJ_DIR)/engine/%.o,$(ENGINE_C_SOURCES))
APP_OBJS      := $(OBJ_DIR)/app/main.o
CIMGUI_OBJS   := \
    $(OBJ_DIR)/cimgui/cimgui.o \
    $(OBJ_DIR)/cimgui/imgui/imgui.o \
    $(OBJ_DIR)/cimgui/imgui/imgui_draw.o \
    $(OBJ_DIR)/cimgui/imgui/imgui_tables.o \
    $(OBJ_DIR)/cimgui/imgui/imgui_widgets.o \
    $(OBJ_DIR)/cimgui/imgui/imgui_demo.o \
    $(OBJ_DIR)/engine/bedrock/gfx/simgui_impl.o
SOKOL_OBJS    := $(OBJ_DIR)/sokol/sokol_gfx.o $(OBJ_DIR)/sokol/sokol_log.o

OBJECTS := $(ENGINE_C_OBJS) $(APP_OBJS) $(CIMGUI_OBJS) $(SOKOL_OBJS)

GENERATED_SHADER := $(SHADER_STAGE)/bedrock/gfx/generated_shader.h
SDFTEXT_SHADER   := $(SHADER_STAGE)/bedrock/gfx/sdftext_shader.h

JTASK_WATCH_SRCS := $(wildcard $(ENGINE_EXT)/jtask/src/*.c) \
                    $(wildcard $(ENGINE_EXT)/jtask/src/*.h) \
                    $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)

.PHONY: all jtask bundle workdir run-variant test test-quick test-sanitizers clean

all: $(TARGET) $(BUNDLE) workdir

jtask: $(JTASK_LIB)

$(JTASK_LIB): $(JTASK_WATCH_SRCS)
	@$(MAKE) -C $(ENGINE_EXT)/jtask MODE=checked BUILD_DIR=$(JTASK_BUILD) EXTRA_CFLAGS="$(SAN_FLAGS)" $(JTASK_LIB)

$(GENERATED_SHADER): $(ENGINE_SRC)/shader/shader_core.glsl $(ENGINE_SRC)/shader/user_fragment.glsl $(ENGINE_SRC)/shader/shader_utils.glsl
	@mkdir -p $(SHADER_STAGE)/bedrock/gfx
	cp $(ENGINE_SRC)/shader/user_fragment.glsl $(SHADER_STAGE)/user_fragment.glsl
	cp $(ENGINE_SRC)/shader/shader_utils.glsl $(SHADER_STAGE)/shader_utils.glsl
	sed '/^@header/d' $(ENGINE_SRC)/shader/shader_core.glsl > $(SHADER_STAGE)/_shader_core_c.glsl
	$(SOKOL_SHDC) --input $(SHADER_STAGE)/_shader_core_c.glsl --output $(SHADER_STAGE)/generated_shader.h --slang metal_macos:hlsl5 --format sokol
	cp $(SHADER_STAGE)/generated_shader.h $(GENERATED_SHADER)

$(SDFTEXT_SHADER): $(ENGINE_SRC)/shader/sdftext.glsl
	@mkdir -p $(SHADER_STAGE)/bedrock/gfx
	$(SOKOL_SHDC) --input $(ENGINE_SRC)/shader/sdftext.glsl --output $(SHADER_STAGE)/sdftext_shader.h --slang metal_macos:hlsl5 --format sokol
	cp $(SHADER_STAGE)/sdftext_shader.h $(SDFTEXT_SHADER)

$(OBJ_DIR)/engine/bedrock/gfx/render.o \
$(OBJ_DIR)/engine/bedrock/gfx/sprite_batch.o \
$(OBJ_DIR)/engine/bedrock/gfx/graphics.o \
$(OBJ_DIR)/engine/bedrock/gfx/pipeline_cache.o: $(GENERATED_SHADER)

$(OBJ_DIR)/engine/bedrock/gfx/sdf_text_pipeline.o: $(SDFTEXT_SHADER)

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/app/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/cimgui/%.o: $(ENGINE_EXT)/cimgui/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/engine/bedrock/gfx/simgui_impl.o: $(ENGINE_SRC)/bedrock/gfx/simgui_impl.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/sokol/sokol_gfx.o: $(ENGINE_EXT)/sokol/c/sokol_gfx.c $(ENGINE_EXT)/sokol/c/sokol_gfx.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -g $(SAN_FLAGS) -DIMPL -DSOKOL_DUMMY_BACKEND -I$(ENGINE_EXT)/sokol/c $< -o $@

$(OBJ_DIR)/sokol/sokol_log.o: $(ENGINE_EXT)/sokol/c/sokol_log.c $(ENGINE_EXT)/sokol/c/sokol_log.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -g $(SAN_FLAGS) -DIMPL -DSOKOL_DUMMY_BACKEND -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

bundle: $(BUNDLE)

$(BUNDLE): scripts/bundle.mjs \
           scripts/game/messages/00_service_messages.ts \
           scripts/services/peer_service.ts \
           scripts/services/memhog_service.ts \
           $(ENGINE_ROOT)/scripts/rt/render_service.js \
           $(ENGINE_ROOT)/scripts/bedrock/00_time.ts \
           $(ENGINE_ROOT)/scripts/bedrock/00_types.ts \
           $(ENGINE_ROOT)/scripts/bedrock/01_long_event_handler.ts \
           $(ENGINE_ROOT)/scripts/bedrock/02_game_init.ts \
           $(ENGINE_ROOT)/scripts/bedrock/03_frame_callbacks.ts \
           $(ENGINE_ROOT)/scripts/bedrock/03_loader.ts \
           $(ENGINE_ROOT)/scripts/bedrock/99_startup.ts \
           $(ENGINE_ROOT)/scripts/config/00_run_mode.ts
	@node --no-warnings scripts/bundle.mjs $(ENGINE_ROOT)/scripts scripts $(BUNDLE) $(SERVICES_OUT)

workdir: $(BUNDLE)
	@mkdir -p $(WORKDIR)/res/fonts
	@cp -f $(ENGINE_EXT)/cimgui/imgui/misc/fonts/DroidSans.ttf $(WORKDIR)/res/fonts/LiberationSans.ttf
	@ln -sfn $(abspath $(ENGINE_EXT)) $(WORKDIR)/external
	@ln -sfn $(abspath $(ENGINE_ROOT)/scripts/rt) $(WORKDIR)/engine_rt
	@ln -sfn $(abspath scripts) $(WORKDIR)/scripts
	@ln -sfn $(abspath $(BUNDLE_DIR)) $(WORKDIR)/bundle
	@ln -sfn $(abspath $(SERVICES_OUT)) $(WORKDIR)/services

run-variant: all
	@mkdir -p $(LOG_DIR)
	@echo "[service-messages] running variant=$(VARIANT_DIR) (mode=$${RUN_MODE:-full})..."
	@cd $(WORKDIR) && MallocScribble=1 MallocPreScribble=1 MallocGuardEdges=1 ARC_HEADLESS_HZ=1000 ../service_messages $${RUN_MODE:+--mode $$RUN_MODE} > ../../logs/run_$(VARIANT_DIR).log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_$(VARIANT_DIR).log").read_text("utf-8", errors="replace"); assert "[service-messages] ALL CHECKS PASSED" in t, f"missing PASS marker in run_$(VARIANT_DIR).log:\n{t}"; assert "ThreadSanitizer:" not in t and "AddressSanitizer:" not in t and "runtime error:" not in t, f"sanitizer error in run_$(VARIANT_DIR).log:\n{t}"'

test: test-quick test-sanitizers

test-quick:
	@mkdir -p $(LOG_DIR)
	@$(MAKE) -j8 --no-print-directory SANITIZE=none run-variant

test-sanitizers:
	@mkdir -p $(LOG_DIR)
	@$(MAKE) -j8 --no-print-directory SANITIZE=ubsan run-variant
	@$(MAKE) -j8 --no-print-directory SANITIZE=address all
	@$(MAKE) -j8 --no-print-directory SANITIZE=thread all
	@printf 'int main(void){return 0;}\n' > $(ROOT_BUILD)/_san_host_probe.c
	@for pair in "address:-fsanitize=address" "thread:-fsanitize=thread"; do \
	  san="$${pair%%:*}"; flag="$${pair#*:}"; exe="$(ROOT_BUILD)/_san_probe_$$san"; \
	  $(CC) $$flag $(ROOT_BUILD)/_san_host_probe.c -o "$$exe"; \
	  if MallocNanoZone=0 ASAN_OPTIONS=detect_leaks=0 perl -e 'alarm 3; exec @ARGV' "$$exe" >/dev/null 2>&1; then \
	    $(MAKE) --no-print-directory SANITIZE=$$san run-variant; \
	  else \
	    echo "[service-messages] NOTE: host OS kernel cannot initialize $$san shadow memory on empty main() (compiled build/$$san target verified; runtime skipped on this kernel)"; \
	  fi; \
	done
	@echo "[service-messages] ALL EXECUTABLE SANITIZER VARIANTS PASSED"

clean:
	rm -rf $(ROOT_BUILD)

-include $(OBJECTS:.o=.d)
