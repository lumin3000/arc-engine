# mesh-anim — generic mesh path testbed (core + gfx + anim): instanced meshes, the plain mesh
# queue, one ozz skinned actor, and the three per-frame draw queue limits.
# HOST=headless (default) uses the sokol dummy backend: every draw goes through the real
# queueing, sorting, binding, and submit code, but no pixels are produced.
# HOST=window opens a Metal window; test-shot uses it to compare a screenshot of the scene
# with the image under expected/.
# Deliberately excludes splat, noise, sprite/font/imgui bindings, and colony scripts.

ENGINE_ROOT := ../..
ENGINE_SRC  := $(ENGINE_ROOT)/src
ENGINE_EXT  := $(ENGINE_ROOT)/external

SHELL := /bin/bash
UNAME_S := $(shell uname -s)
ifneq ($(UNAME_S),Darwin)
$(error mesh-anim currently targets macOS)
endif

HOST ?= headless
ifeq ($(HOST),headless)
BUILD_DIR     := build
SOKOL_BACKEND := -DSOKOL_DUMMY_BACKEND
HOST_FLAGS    := $(SOKOL_BACKEND) -DARC_HEADLESS -DSOKOL_IMGUI_NO_SOKOL_APP
HOST_LDFLAGS  :=
else ifeq ($(HOST),window)
BUILD_DIR     := build/window
SOKOL_BACKEND := -DSOKOL_METAL
HOST_FLAGS    := $(SOKOL_BACKEND)
HOST_LDFLAGS  := -framework Cocoa -framework QuartzCore -framework Metal -framework MetalKit
else
$(error Unsupported HOST=$(HOST); expected headless or window)
endif
OBJ_DIR      := $(BUILD_DIR)/obj
SHADER_STAGE := $(BUILD_DIR)/shader_gen
WORKDIR      := $(BUILD_DIR)/workdir
LOG_DIR      := $(BUILD_DIR)/logs
JTASK_BUILD  := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB    := $(JTASK_BUILD)/lib/libjtask.a
TARGET       := $(BUILD_DIR)/mesh_anim
BUNDLE       := $(BUILD_DIR)/game_service.js
SOKOL_SHDC   ?= sokol-shdc

CC  := clang
CXX := clang++

HOST_FLAGS += -DMA_ENABLE_ONLY_SPECIFIC_BACKENDS -DMA_ENABLE_NULL

COMMON_INCLUDES := -I$(SHADER_STAGE) -Isrc -I$(ENGINE_SRC) \
                   -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/sokol/c -I$(ENGINE_EXT)/stb \
                   -I$(ENGINE_EXT)/jtask/src -I$(ENGINE_EXT)/quickjs \
                   -I$(ENGINE_EXT)/jtask/compat -I$(ENGINE_EXT)/ltask/src \
                   -I$(ENGINE_EXT)/cimgui -I$(ENGINE_EXT)/cimgui/imgui

CFLAGS   := -std=c11 -Wall -Wextra -O2 -g -Wno-unused-parameter -Wno-missing-field-initializers \
            $(HOST_FLAGS) $(COMMON_INCLUDES)
CXXFLAGS := -std=c++11 -O2 -g -Wno-unused-parameter $(HOST_FLAGS) $(COMMON_INCLUDES)
LDFLAGS  := -lpthread -lm $(HOST_LDFLAGS)

# core + host, plus the gfx module's script-facing mesh bindings.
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
    $(ENGINE_SRC)/bindings/diag_bindings.c \
    $(ENGINE_SRC)/bindings/engine_bindings.c \
    $(ENGINE_SRC)/bindings/graphics_bindings.c \
    $(ENGINE_SRC)/bindings/loader_buffer.c \
    $(ENGINE_SRC)/bindings/unified_mesh.c \
    $(ENGINE_SRC)/types.c

# anim module: ozz-animation runtime + the engine's C wrapper.
OZZ_DIR      := $(ENGINE_EXT)/ozz-animation
OZZ_CXXFLAGS := -std=c++17 -O2 -g -Wno-unused-parameter $(HOST_FLAGS) \
                -I$(OZZ_DIR)/include -I$(OZZ_DIR)/src -I$(OZZ_DIR)/samples \
                -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/sokol/c
OZZ_CC_SOURCES := \
    $(OZZ_DIR)/src/animation/runtime/animation.cc \
    $(OZZ_DIR)/src/animation/runtime/animation_utils.cc \
    $(OZZ_DIR)/src/animation/runtime/blending_job.cc \
    $(OZZ_DIR)/src/animation/runtime/local_to_model_job.cc \
    $(OZZ_DIR)/src/animation/runtime/sampling_job.cc \
    $(OZZ_DIR)/src/animation/runtime/skeleton.cc \
    $(OZZ_DIR)/src/animation/runtime/skeleton_utils.cc \
    $(OZZ_DIR)/src/animation/runtime/track.cc \
    $(OZZ_DIR)/src/animation/runtime/track_sampling_job.cc \
    $(OZZ_DIR)/src/animation/runtime/track_triggering_job.cc \
    $(OZZ_DIR)/src/base/io/archive.cc \
    $(OZZ_DIR)/src/base/io/stream.cc \
    $(OZZ_DIR)/src/base/maths/box.cc \
    $(OZZ_DIR)/src/base/maths/math_archive.cc \
    $(OZZ_DIR)/src/base/maths/simd_math.cc \
    $(OZZ_DIR)/src/base/maths/simd_math_archive.cc \
    $(OZZ_DIR)/src/base/maths/soa_math_archive.cc \
    $(OZZ_DIR)/src/base/memory/allocator.cc \
    $(OZZ_DIR)/src/base/containers/string_archive.cc \
    $(OZZ_DIR)/src/base/encode/group_varint.cc \
    $(OZZ_DIR)/src/base/log.cc \
    $(OZZ_DIR)/src/base/platform.cc \
    $(OZZ_DIR)/samples/framework/mesh.cc
OZZ_OBJS := $(patsubst $(OZZ_DIR)/%.cc,$(OBJ_DIR)/ozz/%.o,$(OZZ_CC_SOURCES)) \
            $(OBJ_DIR)/engine/bedrock/ozz/ozzutil.o

ifeq ($(HOST),headless)
ENGINE_C_SOURCES += $(ENGINE_SRC)/bedrock/engine_headless.c
endif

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
HOST_OBJS     :=
ifeq ($(HOST),window)
SOKOL_OBJS    += $(OBJ_DIR)/sokol/sokol_app.o $(OBJ_DIR)/sokol/sokol_glue.o
HOST_OBJS     := $(OBJ_DIR)/engine/bedrock/screenshot.o
endif

OBJECTS := $(ENGINE_C_OBJS) $(APP_OBJS) $(CIMGUI_OBJS) $(SOKOL_OBJS) $(OZZ_OBJS) $(HOST_OBJS)

GENERATED_SHADER := $(SHADER_STAGE)/bedrock/gfx/generated_shader.h
SDFTEXT_SHADER   := $(SHADER_STAGE)/bedrock/gfx/sdftext_shader.h
SKINNED_SHADER   := $(SHADER_STAGE)/bedrock/ozz/skinned_shader.h

JTASK_WATCH_SRCS := $(wildcard $(ENGINE_EXT)/jtask/src/*.c) \
                    $(wildcard $(ENGINE_EXT)/jtask/src/*.h) \
                    $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)

.PHONY: all jtask bundle workdir test test-shot run-shot bless-shot clean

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

$(SKINNED_SHADER): $(ENGINE_SRC)/shader/skinned.glsl
	@mkdir -p $(SHADER_STAGE)/bedrock/ozz
	$(SOKOL_SHDC) --input $(ENGINE_SRC)/shader/skinned.glsl --output $(SKINNED_SHADER) --slang metal_macos:hlsl5 --format sokol

$(OBJ_DIR)/engine/bedrock/gfx/render.o \
$(OBJ_DIR)/engine/bedrock/gfx/sprite_batch.o \
$(OBJ_DIR)/engine/bedrock/gfx/graphics.o \
$(OBJ_DIR)/engine/bedrock/gfx/pipeline_cache.o \
$(OBJ_DIR)/engine/bindings/unified_mesh.o: $(GENERATED_SHADER)

$(OBJ_DIR)/engine/bedrock/gfx/sdf_text_pipeline.o: $(SDFTEXT_SHADER)

$(OBJ_DIR)/app/main.o: $(SKINNED_SHADER)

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

$(OBJ_DIR)/ozz/%.o: $(OZZ_DIR)/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(OZZ_CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/engine/bedrock/ozz/ozzutil.o: $(ENGINE_SRC)/bedrock/ozz/ozzutil.cc
	@mkdir -p $(dir $@)
	$(CXX) $(OZZ_CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/sokol/%.o: $(ENGINE_EXT)/sokol/c/%.c $(ENGINE_EXT)/sokol/c/%.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL $(SOKOL_BACKEND) -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

bundle: $(BUNDLE)

$(BUNDLE): scripts/bundle.mjs scripts/game/mesh/00_mesh_anim.ts \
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

# Runs one overflow mode and requires: non-zero exit, the fatal line naming the queue and its
# limit, and no sign that the script kept running past the overflowing call.
# $(1) = mode, $(2) = expected fatal text
define RUN_OVERFLOW
	@set +e; cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 ../mesh_anim --mode $(1) > ../logs/run_$(1).log 2>&1; rc=$$?; set -e; \
	  echo "[mesh-anim] --mode $(1) exited rc=$$rc"; \
	  if [ "$$rc" -eq 0 ]; then echo "expected non-zero exit on --mode $(1), got 0" >&2; exit 1; fi
	@python3 -c 'import pathlib, sys; t = pathlib.Path("$(LOG_DIR)/run_$(1).log").read_text("utf-8", errors="replace"); want = sys.argv[1]; assert want in t, f"missing {want!r} in run_$(1).log:\n{t[-4000:]}"; assert "OVERFLOW NOT DETECTED" not in t, f"script ran past the overflow in run_$(1).log:\n{t[-4000:]}"; print("[mesh-anim]   " + [l for l in t.splitlines() if want in l][0])' "$(2)"
endef

test: all
	@mkdir -p $(LOG_DIR)
	@echo "[mesh-anim] 1/5 verifying bundle excludes colony framework and binary excludes splat..."
	@python3 -c 'import pathlib, subprocess; b = pathlib.Path("$(BUNDLE)").read_text("utf-8"); assert "TickManager" not in b and "TickScheduler" not in b, "colony symbols leaked into mesh-anim bundle"; syms = subprocess.check_output(["nm", "$(TARGET)"], text=True); assert "splat_render_offscreen" not in syms, "splat leaked into mesh-anim binary"'
	@echo "[mesh-anim] 2/5 running scene: instanced meshes + mesh queue + skinned actor..."
	@cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 ../mesh_anim > ../logs/run_scene.log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_scene.log").read_text("utf-8", errors="replace"); assert "[mesh-anim] PASS" in t, f"missing PASS marker in run_scene.log:\n{t[-4000:]}"; assert "[FATAL]" not in t and "JS_ERROR" not in t, f"unexpected error in run_scene.log:\n{t[-4000:]}"; print("[mesh-anim]   " + [l for l in t.splitlines() if "[mesh-anim] PASS" in l][0])'
	@echo "[mesh-anim] 3/5 submitting 16,385 mesh draws in one frame (F5)..."
	$(call RUN_OVERFLOW,overflow-mesh,[FATAL] [graphics] mesh draw queue (MAX_MESH_QUEUE) is full: limit=16384)
	@echo "[mesh-anim] 4/5 submitting 1,025 instanced draw requests in one frame (F5)..."
	$(call RUN_OVERFLOW,overflow-instanced,[FATAL] [graphics] instanced draw request queue (MAX_INSTANCED_QUEUE) is full: limit=1024)
	@echo "[mesh-anim] 5/5 submitting 8,193 instances in one frame (F5)..."
	$(call RUN_OVERFLOW,overflow-instances,[FATAL] [graphics] instance data pool (MAX_INSTANCE_BATCH) is full: limit=8192)
	@echo "[mesh-anim] ALL CHECKS PASSED"

# Screenshot check (window host). The expected image is stored per platform; a pixel counts
# as different when a channel is off by more than SHOT_TOLERANCE.
EXPECTED_SHOT      := expected/macos/scene.png
IMGCMP             := ../build/imgcmp
SHOT_TOLERANCE     := 16
SHOT_MAX_DIFFERING := 64

$(IMGCMP): ../tools/imgcmp.c
	@mkdir -p $(dir $@)
	$(CC) -std=c11 -O2 -w -I$(ENGINE_EXT)/stb $< -o $@

# Runs one shot mode in a 640x360 window and requires the PASS line and the screenshot file.
# $(1) = mode
define RUN_SHOT
	@rm -f $(WORKDIR)/shot_$(1).png
	@cd $(WORKDIR) && MTL_HUD_ENABLED=0 ARC_WINDOW_MAIN_DISPLAY=1 ARC_WINDOW_SIZE=640x360 ARC_HIGH_DPI=0 \
	  perl -e 'alarm 60; exec @ARGV' ../mesh_anim --mode $(1) > ../logs/run_$(1).log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_$(1).log").read_text("utf-8", errors="replace"); assert "[mesh-anim] PASS" in t, f"missing PASS marker in run_$(1).log:\n{t[-4000:]}"; assert "[FATAL]" not in t and "JS_ERROR" not in t, f"unexpected error in run_$(1).log:\n{t[-4000:]}"; assert pathlib.Path("$(WORKDIR)/shot_$(1).png").stat().st_size > 0'
endef

test-shot:
	@$(MAKE) --no-print-directory HOST=window run-shot

run-shot: all $(IMGCMP)
ifneq ($(HOST),window)
	$(error run-shot needs HOST=window; use make test-shot)
endif
	@mkdir -p $(LOG_DIR)
	@echo "[mesh-anim] shot 1/3 rendering the scene in a window with the actor's pose held..."
	$(call RUN_SHOT,shot)
	@echo "[mesh-anim] shot 2/3 comparing with $(EXPECTED_SHOT)..."
	@$(IMGCMP) $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)
	@echo "[mesh-anim] shot 3/3 a different actor pose must not match the expected image..."
	$(call RUN_SHOT,shot-alt)
	@set +e; $(IMGCMP) $(WORKDIR)/shot_shot-alt.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING) > $(LOG_DIR)/imgcmp_shot-alt.log 2>&1; rc=$$?; set -e; \
	  cat $(LOG_DIR)/imgcmp_shot-alt.log; \
	  if [ "$$rc" -ne 1 ]; then echo "expected imgcmp to reject the other pose (exit 1), got $$rc" >&2; exit 1; fi
	@echo "[mesh-anim] SHOT CHECKS PASSED"

# Replaces the expected image with the last test-shot capture. Look at the capture first.
bless-shot:
	@mkdir -p $(dir $(EXPECTED_SHOT))
	cp build/window/workdir/shot_shot.png $(EXPECTED_SHOT)

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
