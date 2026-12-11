# splat-neutral — the splat module on its own (core + gfx + splat) with the engine's empty
# splat_user.glsl: a sphere and a cube of splats, an art mesh box, an art surface ground, the sun
# and one local light, all generated in src/main.c. Opens a Metal window; `make test` compares a
# screenshot with the image under expected/ and checks that nothing the build produced carries a
# consumer's vocabulary.
# Deliberately excludes ozz, noise, sprite/font/imgui bindings, the mesh bindings, and colony scripts.

ENGINE_ROOT := ../..
ENGINE_SRC  := $(ENGINE_ROOT)/src
ENGINE_EXT  := $(ENGINE_ROOT)/external

SHELL := /bin/bash
UNAME_S := $(shell uname -s)
ifneq ($(UNAME_S),Darwin)
$(error splat-neutral currently targets macOS)
endif

BUILD_DIR     := build
SOKOL_BACKEND := -DSOKOL_METAL
OBJ_DIR      := $(BUILD_DIR)/obj
SHADER_STAGE := $(BUILD_DIR)/shader_gen
WORKDIR      := $(BUILD_DIR)/workdir
LOG_DIR      := $(BUILD_DIR)/logs
JTASK_BUILD  := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB    := $(JTASK_BUILD)/lib/libjtask.a
TARGET       := $(BUILD_DIR)/splat_neutral
BUNDLE       := $(BUILD_DIR)/game_service.js
SOKOL_SHDC   ?= sokol-shdc

CC  := clang
CXX := clang++

HOST_FLAGS := $(SOKOL_BACKEND) -DMA_ENABLE_ONLY_SPECIFIC_BACKENDS -DMA_ENABLE_NULL

COMMON_INCLUDES := -I$(SHADER_STAGE) -Isrc -I$(ENGINE_SRC) \
                   -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/sokol/c -I$(ENGINE_EXT)/stb \
                   -I$(ENGINE_EXT)/jtask/src -I$(ENGINE_EXT)/quickjs \
                   -I$(ENGINE_EXT)/jtask/compat -I$(ENGINE_EXT)/ltask/src \
                   -I$(ENGINE_EXT)/cimgui -I$(ENGINE_EXT)/cimgui/imgui

CFLAGS   := -std=c11 -Wall -Wextra -O2 -g -Wno-unused-parameter -Wno-missing-field-initializers \
            $(HOST_FLAGS) $(COMMON_INCLUDES)
CXXFLAGS := -std=c++11 -O2 -g -Wno-unused-parameter $(HOST_FLAGS) $(COMMON_INCLUDES)
LDFLAGS  := -lpthread -lm -framework Cocoa -framework QuartzCore -framework Metal -framework MetalKit

# core + the window host, then the splat module.
ENGINE_C_SOURCES := \
    $(ENGINE_SRC)/bedrock/engine_main.c \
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
    $(ENGINE_SRC)/bedrock/splat/splat.c \
    $(ENGINE_SRC)/bedrock/splat/artmesh.c \
    $(ENGINE_SRC)/bedrock/splat/artsurface.c \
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
SOKOL_OBJS    := $(OBJ_DIR)/sokol/sokol_gfx.o $(OBJ_DIR)/sokol/sokol_log.o \
                 $(OBJ_DIR)/sokol/sokol_app.o $(OBJ_DIR)/sokol/sokol_glue.o
HOST_OBJS     := $(OBJ_DIR)/engine/bedrock/screenshot.o

OBJECTS := $(ENGINE_C_OBJS) $(APP_OBJS) $(CIMGUI_OBJS) $(SOKOL_OBJS) $(HOST_OBJS)

GENERATED_SHADER := $(SHADER_STAGE)/bedrock/gfx/generated_shader.h
SDFTEXT_SHADER   := $(SHADER_STAGE)/bedrock/gfx/sdftext_shader.h
SPLAT_SHADER     := $(SHADER_STAGE)/splat_shader.h
# The splat shader is built for the three targets a consumer ships on.
SPLAT_SLANG      := metal_macos:hlsl5:glsl300es

JTASK_WATCH_SRCS := $(wildcard $(ENGINE_EXT)/jtask/src/*.c) \
                    $(wildcard $(ENGINE_EXT)/jtask/src/*.h) \
                    $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)

.PHONY: all jtask bundle workdir test run-shot bless-shot clean

all: $(TARGET) $(BUNDLE) workdir

jtask: $(JTASK_LIB)

$(JTASK_LIB): $(JTASK_WATCH_SRCS)
	@$(MAKE) -C $(ENGINE_EXT)/jtask MODE=checked BUILD_DIR=$(JTASK_BUILD) $(JTASK_LIB)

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

# The way a consumer builds it: splat.glsl and a splat_user.glsl copied side by side into the
# build directory. Here the second file is the engine's own, which changes nothing.
$(SPLAT_SHADER): $(ENGINE_SRC)/shader/splat.glsl $(ENGINE_SRC)/shader/splat_user.glsl
	@mkdir -p $(SHADER_STAGE)
	cp $(ENGINE_SRC)/shader/splat.glsl $(SHADER_STAGE)/splat.glsl
	cp $(ENGINE_SRC)/shader/splat_user.glsl $(SHADER_STAGE)/splat_user.glsl
	$(SOKOL_SHDC) --input $(SHADER_STAGE)/splat.glsl --output $(SPLAT_SHADER) --slang $(SPLAT_SLANG) --format sokol

$(OBJ_DIR)/engine/bedrock/gfx/render.o \
$(OBJ_DIR)/engine/bedrock/gfx/sprite_batch.o \
$(OBJ_DIR)/engine/bedrock/gfx/graphics.o \
$(OBJ_DIR)/engine/bedrock/gfx/pipeline_cache.o: $(GENERATED_SHADER)

$(OBJ_DIR)/engine/bedrock/gfx/sdf_text_pipeline.o: $(SDFTEXT_SHADER)

$(OBJ_DIR)/engine/bedrock/splat/splat.o \
$(OBJ_DIR)/engine/bedrock/splat/artmesh.o \
$(OBJ_DIR)/engine/bedrock/splat/artsurface.o: $(SPLAT_SHADER)

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.m
	@mkdir -p $(dir $@)
	$(CC) -x objective-c $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/app/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/cimgui/%.o: $(ENGINE_EXT)/cimgui/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/engine/bedrock/gfx/simgui_impl.o: $(ENGINE_SRC)/bedrock/gfx/simgui_impl.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/sokol/%.o: $(ENGINE_EXT)/sokol/c/%.c $(ENGINE_EXT)/sokol/c/%.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL $(SOKOL_BACKEND) -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

bundle: $(BUNDLE)

$(BUNDLE): scripts/bundle.mjs scripts/game/neutral/00_splat_neutral.ts \
           $(ENGINE_ROOT)/scripts/rt/render_service.js \
           $(ENGINE_ROOT)/scripts/bedrock/00_time.ts \
           $(ENGINE_ROOT)/scripts/bedrock/00_types.ts \
           $(ENGINE_ROOT)/scripts/bedrock/01_long_event_handler.ts \
           $(ENGINE_ROOT)/scripts/bedrock/02_game_init.ts \
           $(ENGINE_ROOT)/scripts/bedrock/03_frame_callbacks.ts \
           $(ENGINE_ROOT)/scripts/bedrock/03_loader.ts \
           $(ENGINE_ROOT)/scripts/bedrock/99_startup.ts \
           $(ENGINE_ROOT)/scripts/config/00_run_mode.ts
	@node --no-warnings scripts/bundle.mjs $(ENGINE_ROOT)/scripts scripts $(BUNDLE)

workdir: $(BUNDLE)
	@mkdir -p $(WORKDIR)/res/fonts
	@cp -f $(ENGINE_EXT)/cimgui/imgui/misc/fonts/DroidSans.ttf $(WORKDIR)/res/fonts/LiberationSans.ttf
	@ln -sfn $(abspath $(ENGINE_EXT)) $(WORKDIR)/external
	@ln -sfn $(abspath $(ENGINE_ROOT)/scripts/rt) $(WORKDIR)/engine_rt
	@ln -sfn $(abspath scripts) $(WORKDIR)/scripts
	@ln -sfn $(abspath $(BUILD_DIR)) $(WORKDIR)/bundle

# Screenshot check. The expected image is stored per platform; a pixel counts as different when
# a channel is off by more than SHOT_TOLERANCE.
EXPECTED_SHOT      := expected/macos/scene.png
IMGCMP             := ../build/imgcmp
SHOT_TOLERANCE     := 16
SHOT_MAX_DIFFERING := 64
# Words of the consumer the splat module was first written for. None may be left in the engine's
# sources or in what this build made from them.
CONSUMER_WORDS     := crew|portrait|harbor|hull|cheek|collar|\bArc\b

$(IMGCMP): ../tools/imgcmp.c
	@mkdir -p $(dir $@)
	$(CC) -std=c11 -O2 -w -I$(ENGINE_EXT)/stb $< -o $@

# Runs one mode in a 640x360 window and requires the PASS line and the screenshot file.
# $(1) = mode
define RUN_SHOT
	@rm -f $(WORKDIR)/shot_$(1).png
	@cd $(WORKDIR) && MTL_HUD_ENABLED=0 ARC_WINDOW_MAIN_DISPLAY=1 ARC_WINDOW_SIZE=640x360 ARC_HIGH_DPI=0 \
	  perl -e 'alarm 60; exec @ARGV' ../splat_neutral --mode $(1) > ../logs/run_$(1).log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_$(1).log").read_text("utf-8", errors="replace"); assert "[splat-neutral] PASS" in t, f"missing PASS marker in run_$(1).log:\n{t[-4000:]}"; assert "[FATAL]" not in t and "JS_ERROR" not in t, f"unexpected error in run_$(1).log:\n{t[-4000:]}"; assert pathlib.Path("$(WORKDIR)/shot_$(1).png").stat().st_size > 0; print("[splat-neutral]   " + [l for l in t.splitlines() if "[splat-neutral] PASS" in l][0])'
endef

test: run-shot

run-shot: all $(IMGCMP)
	@mkdir -p $(LOG_DIR)
	@echo "[splat-neutral] 1/4 no consumer vocabulary in the engine sources or in this build's shader, script bundle and binary..."
	@set +e; grep -rnEi '$(CONSUMER_WORDS)' $(ENGINE_SRC) $(ENGINE_ROOT)/scripts $(SHADER_STAGE)/splat.glsl $(SHADER_STAGE)/splat_user.glsl $(SPLAT_SHADER) $(BUNDLE) > $(LOG_DIR)/consumer_words.log; \
	  strings -a $(TARGET) | grep -nEi '$(CONSUMER_WORDS)' >> $(LOG_DIR)/consumer_words.log; set -e; \
	  if [ -s $(LOG_DIR)/consumer_words.log ]; then head -20 $(LOG_DIR)/consumer_words.log; echo "consumer vocabulary found, see $(LOG_DIR)/consumer_words.log" >&2; exit 1; fi
	@echo "[splat-neutral] 2/4 rendering the scene in a window..."
	$(call RUN_SHOT,shot)
	@echo "[splat-neutral] 3/4 comparing with $(EXPECTED_SHOT)..."
	@$(IMGCMP) $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)
	@echo "[splat-neutral] 4/4 the same scene under another sun must not match the expected image..."
	$(call RUN_SHOT,shot-alt)
	@set +e; $(IMGCMP) $(WORKDIR)/shot_shot-alt.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING) > $(LOG_DIR)/imgcmp_shot-alt.log 2>&1; rc=$$?; set -e; \
	  cat $(LOG_DIR)/imgcmp_shot-alt.log; \
	  if [ "$$rc" -ne 1 ]; then echo "expected imgcmp to reject the other sun (exit 1), got $$rc" >&2; exit 1; fi
	@echo "[splat-neutral] ALL CHECKS PASSED"

# Replaces the expected image with the last capture. Look at the capture first.
bless-shot:
	@mkdir -p $(dir $(EXPECTED_SHOT))
	cp $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT)

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
