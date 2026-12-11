# boot-headless — minimal headless engine consumer testbed (core + headless).
# Deliberately excludes graphics_bindings.c, splat, ozz, noise, and colony scripts.

ENGINE_ROOT := ../..
ENGINE_SRC  := $(ENGINE_ROOT)/src
ENGINE_EXT  := $(ENGINE_ROOT)/external

SHELL := /bin/bash
UNAME_S := $(shell uname -s)
ifneq ($(UNAME_S),Darwin)
$(error boot-headless currently targets macOS headless host)
endif

BUILD_DIR    := build
OBJ_DIR      := $(BUILD_DIR)/obj
SHADER_STAGE := $(BUILD_DIR)/shader_gen
WORKDIR      := $(BUILD_DIR)/workdir
JTASK_BUILD  := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB    := $(JTASK_BUILD)/lib/libjtask.a
TARGET       := $(BUILD_DIR)/boot_headless
BUNDLE       := $(BUILD_DIR)/game_service.js
SERVICES_OUT := $(BUILD_DIR)/services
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
            $(HEADLESS_FLAGS) $(COMMON_INCLUDES)
CXXFLAGS := -std=c++11 -O2 -g -Wno-unused-parameter $(HEADLESS_FLAGS) $(COMMON_INCLUDES)
LDFLAGS  := -lpthread -lm

# Core + headless + minimal bedrock host dependencies required by engine_main.c before Stage 6.
# Only core JS bindings (engine_bindings, diag_bindings, loader_buffer) are compiled.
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

CXX_SOURCES := \
    $(ENGINE_EXT)/cimgui/cimgui.cpp \
    $(ENGINE_EXT)/cimgui/imgui/imgui.cpp \
    $(ENGINE_EXT)/cimgui/imgui/imgui_draw.cpp \
    $(ENGINE_EXT)/cimgui/imgui/imgui_tables.cpp \
    $(ENGINE_EXT)/cimgui/imgui/imgui_widgets.cpp \
    $(ENGINE_EXT)/cimgui/imgui/imgui_demo.cpp \
    $(ENGINE_SRC)/bedrock/gfx/simgui_impl.cpp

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

.PHONY: all jtask bundle workdir test clean

all: $(TARGET) $(BUNDLE) workdir

jtask: $(JTASK_LIB)

JTASK_WATCH_SRCS := $(wildcard $(ENGINE_EXT)/jtask/src/*.c) \
                    $(wildcard $(ENGINE_EXT)/jtask/src/*.h) \
                    $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)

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
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL -DSOKOL_DUMMY_BACKEND -I$(ENGINE_EXT)/sokol/c $< -o $@

$(OBJ_DIR)/sokol/sokol_log.o: $(ENGINE_EXT)/sokol/c/sokol_log.c $(ENGINE_EXT)/sokol/c/sokol_log.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL -DSOKOL_DUMMY_BACKEND -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

bundle: $(BUNDLE)

$(BUNDLE): scripts/bundle.mjs scripts/game/boot/00_boot_headless.ts \
           scripts/services/hang_service.ts \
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
	@ln -sfn $(abspath $(BUILD_DIR)) $(WORKDIR)/bundle
	@ln -sfn $(abspath $(SERVICES_OUT)) $(WORKDIR)/services

test: all
	@mkdir -p $(BUILD_DIR)/logs
	@echo "[boot-headless] 1/9 verifying bundle excludes colony framework and binary excludes graphics_bindings..."
	@python3 -c 'import pathlib, subprocess, sys; b = pathlib.Path("$(BUNDLE)").read_text("utf-8"); assert "TickManager" not in b and "TickScheduler" not in b, "colony symbols leaked into boot-headless bundle"; syms = subprocess.check_output(["nm", "$(TARGET)"], text=True); assert "graphics_upload_queued_file_textures" not in syms, "graphics_bindings leaked into boot-headless binary"'
	@echo "[boot-headless] 2/9 running 120 frames (normal mode)..."
	@cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_normal.log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(BUILD_DIR)/logs/run_normal.log").read_text("utf-8", errors="replace"); assert "[boot-headless] PASS frames=120" in t, f"missing PASS marker in run_normal.log:\n{t}"'
	@echo "[boot-headless] 3/9 running 120 frames (verbose -v mode, verifying F6 diag.memoryUsage)..."
	@cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 ../boot_headless -v > ../logs/run_verbose.log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(BUILD_DIR)/logs/run_verbose.log").read_text("utf-8", errors="replace"); assert "[boot-headless] PASS frames=120" in t, f"missing PASS marker in run_verbose.log:\n{t}"; assert "[RTT] Frame 60 |" in t and "Mem:" in t, f"missing verbose RTT/Mem log in run_verbose.log:\n{t}"; assert "mainthread_run failed" not in t and "SCRIPT_ERROR" not in t, f"unexpected error in run_verbose.log:\n{t}"'
	@echo "[boot-headless] 4/9 verifying clean non-zero exit on startup error (--mode fail)..."
	@set +e; cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 ../boot_headless --mode fail > ../logs/run_fail.log 2>&1; rc=$$?; set -e; \
	  if [ "$$rc" -eq 0 ]; then echo "expected non-zero exit on --mode fail, got 0" >&2; exit 1; fi
	@python3 -c 'import pathlib; t = pathlib.Path("$(BUILD_DIR)/logs/run_fail.log").read_text("utf-8", errors="replace"); assert "intentional startup failure test" in t, f"missing failure message in run_fail.log:\n{t}"'
	@echo "[boot-headless] 5/9 verifying ~5s timeout interrupt and non-zero exit on infinite-loop service (--mode timeout, F4)..."
	@python3 -c 'import os, pathlib, subprocess, time; t0 = time.monotonic(); r = subprocess.run(["../boot_headless", "--mode", "timeout"], cwd="$(WORKDIR)", env=dict(os.environ, ARC_HEADLESS_HZ="120"), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=15); dt = time.monotonic() - t0; pathlib.Path("$(BUILD_DIR)/logs/run_timeout.log").write_text(r.stdout, "utf-8"); print(f"[boot-headless] --mode timeout exited rc={r.returncode} in {dt:.2f}s"); assert r.returncode != 0, f"expected non-zero exit on timeout, got {r.returncode}\n{r.stdout}"; assert 4.0 <= dt <= 12.0, f"expected ~5s timeout duration, got {dt:.2f}s\n{r.stdout}"; assert "[TIMEOUT]" in r.stdout, f"missing [TIMEOUT] in run_timeout.log:\n{r.stdout}"'
	@echo "[boot-headless] 6/9 stdin eval runs by default and is refused with Engine_Config.disable_stdin_eval (F13)..."
	@cd $(WORKDIR) && printf '{"cmd":"eval","js":"6*7"}\n' | ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_eval_on.log 2>&1
	@cd $(WORKDIR) && printf '{"cmd":"eval","js":"6*7"}\n' | BOOT_DISABLE_STDIN_EVAL=1 ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_eval_off.log 2>&1
	@python3 -c 'import pathlib; on = pathlib.Path("$(BUILD_DIR)/logs/run_eval_on.log").read_text("utf-8", errors="replace"); off = pathlib.Path("$(BUILD_DIR)/logs/run_eval_off.log").read_text("utf-8", errors="replace"); done = "[render] stdin eval \u2192 42"; refused = "[stdin] eval refused: disabled by Engine_Config.disable_stdin_eval"; assert done in on and refused not in on, f"eval did not run by default:\n{on[-3000:]}"; assert refused in off and "stdin eval" not in off.replace(refused, ""), f"eval was not refused:\n{off[-3000:]}"; assert "[boot-headless] PASS frames=120" in on and "[boot-headless] PASS frames=120" in off'
	@echo "[boot-headless] 7/9 Engine_Config.master_volume: 0 keeps the default, a negative value is silence (F15)..."
	@cd $(WORKDIR) && BOOT_MASTER_VOLUME=-1 ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_volume_off.log 2>&1
	@cd $(WORKDIR) && BOOT_MASTER_VOLUME=0.6 ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_volume_set.log 2>&1
	@python3 -c 'import pathlib, re; read = lambda n: re.search(r"PASS frames=120 .* volume=(\S+)", pathlib.Path("$(BUILD_DIR)/logs/" + n).read_text("utf-8", errors="replace")); got = [float(read(n).group(1)) for n in ("run_normal.log", "run_volume_off.log", "run_volume_set.log")]; assert got[0] == 0.25 and got[1] == 0.0 and abs(got[2] - 0.6) < 1e-6, f"volumes default/negative/0.6 = {got}"; print(f"[boot-headless]   volumes default/negative/0.6 = {got}")'
	@echo "[boot-headless] 8/9 fixed frame clock: ARC_FIXED_FRAME_SECONDS=0.016 makes elapsed time the frame number times 0.016..."
	@cd $(WORKDIR) && ARC_FIXED_FRAME_SECONDS=0.016 ARC_HEADLESS_HZ=1000 ../boot_headless > ../logs/run_fixed_clock.log 2>&1
	@python3 -c 'import pathlib, re; m = re.search(r"PASS frames=120 .* engine_frame=(\d+) elapsed=(\S+)", pathlib.Path("$(BUILD_DIR)/logs/run_fixed_clock.log").read_text("utf-8", errors="replace")); n, t = int(m.group(1)), float(m.group(2)); assert n >= 120 and abs(t - n * 0.016) < 1e-9, f"frame {n}: elapsed {t}, expected {n * 0.016}"; print(f"[boot-headless]   frame {n}: elapsed {t}")'
	@echo "[boot-headless] 9/9 checking bedrock isolation from the binding layer (F7)..."
	@python3 ../check_bedrock_isolation.py $(ENGINE_SRC)
	@echo "[boot-headless] ALL CHECKS PASSED"

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
