# sprite-ui — the 2D pipeline on its own (core + gfx + sprite2d + text + imgui + input) with the
# engine's stub user_fragment.glsl: sprite-batch rectangles, a line of SDF text and one ImGui
# window in a Metal window; `make test` compares a screenshot with the image under expected/.
# Sources, shader rules, script directories and the binding table all come from modules.mk.

ENGINE_DIR := ../..
ENGINE_SRC := $(ENGINE_DIR)/src
ENGINE_EXT := $(ENGINE_DIR)/external

SHELL := /bin/bash
ifneq ($(shell uname -s),Darwin)
$(error sprite-ui currently targets macOS)
endif

BUILD_DIR   := build
OBJ_DIR     := $(BUILD_DIR)/obj
WORKDIR     := $(BUILD_DIR)/workdir
LOG_DIR     := $(BUILD_DIR)/logs
JTASK_BUILD := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB   := $(JTASK_BUILD)/lib/libjtask.a
TARGET      := $(BUILD_DIR)/sprite_ui
BUNDLE      := $(BUILD_DIR)/game_service.js

ARC_MODULES      := core gfx sprite2d text imgui input
ARC_SHADER_STAGE := $(BUILD_DIR)/shader_gen
include $(ENGINE_DIR)/modules.mk

CC  := clang
CXX := clang++

HOST_FLAGS := -DSOKOL_METAL -DMA_ENABLE_ONLY_SPECIFIC_BACKENDS -DMA_ENABLE_NULL
INCLUDES   := -I$(ARC_SHADER_STAGE) -Isrc -I$(ENGINE_SRC) \
              -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/sokol/c -I$(ENGINE_EXT)/stb \
              -I$(ENGINE_EXT)/jtask/src -I$(ENGINE_EXT)/quickjs \
              -I$(ENGINE_EXT)/jtask/compat -I$(ENGINE_EXT)/ltask/src \
              -I$(ENGINE_EXT)/cimgui -I$(ENGINE_EXT)/cimgui/imgui
CFLAGS     := -std=c11 -Wall -Wextra -O2 -g -Wno-unused-parameter -Wno-missing-field-initializers \
              $(HOST_FLAGS) $(ARC_ENGINE_DEFINES) $(INCLUDES)
CXXFLAGS   := -std=c++11 -O2 -g -Wno-unused-parameter $(HOST_FLAGS) $(INCLUDES)
LDFLAGS    := -lpthread -lm -framework Cocoa -framework QuartzCore -framework Metal -framework MetalKit

ENGINE_OBJS := $(patsubst $(ENGINE_SRC)/%.c,$(OBJ_DIR)/engine/%.o,$(ARC_ENGINE_SOURCES)) \
               $(OBJ_DIR)/engine/bedrock/screenshot.o
CXX_OBJS    := $(patsubst $(ENGINE_DIR)/%.cpp,$(OBJ_DIR)/cxx/%.o,$(ARC_ENGINE_CXX_SOURCES))
SOKOL_OBJS  := $(patsubst %,$(OBJ_DIR)/sokol/sokol_%.o,gfx log app glue)
OBJECTS     := $(ENGINE_OBJS) $(OBJ_DIR)/app/main.o $(CXX_OBJS) $(SOKOL_OBJS)

.PHONY: all test bless-shot clean

all: $(TARGET) $(BUNDLE) workdir

$(JTASK_LIB): $(wildcard $(ENGINE_EXT)/jtask/src/*.[ch]) $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)
	@$(MAKE) -C $(ENGINE_EXT)/jtask MODE=checked BUILD_DIR=$(JTASK_BUILD) $(JTASK_LIB)

$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_generated)): $(ARC_GENERATED_SHADER)
$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_sdftext)): $(ARC_SDFTEXT_SHADER)

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.m
	@mkdir -p $(dir $@)
	$(CC) -x objective-c $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/app/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/cxx/%.o: $(ENGINE_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/sokol/%.o: $(ENGINE_EXT)/sokol/c/%.c $(ENGINE_EXT)/sokol/c/%.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL -DSOKOL_METAL -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

PROJECT_SCRIPTS := scripts/game/ui/00_sprite_ui.ts
$(BUNDLE): ../tools/bundle.mjs $(PROJECT_SCRIPTS) $(ENGINE_DIR)/scripts/rt/render_service.js \
           $(foreach d,$(ARC_ENGINE_SCRIPT_DIRS),$(wildcard $(ENGINE_DIR)/scripts/$(d)/*.ts))
	@node --no-warnings ../tools/bundle.mjs $(ENGINE_DIR)/scripts "$(ARC_ENGINE_SCRIPT_DIRS)" $(BUNDLE) $(PROJECT_SCRIPTS)

.PHONY: workdir
workdir: $(BUNDLE)
	@mkdir -p $(WORKDIR)/res/fonts $(LOG_DIR)
	@cp -f $(ENGINE_EXT)/cimgui/imgui/misc/fonts/DroidSans.ttf $(WORKDIR)/res/fonts/LiberationSans.ttf
	@ln -sfn $(abspath $(ENGINE_EXT)) $(WORKDIR)/external
	@ln -sfn $(abspath $(ENGINE_DIR)/scripts/rt) $(WORKDIR)/engine_rt
	@ln -sfn $(abspath scripts) $(WORKDIR)/scripts
	@ln -sfn $(abspath $(BUILD_DIR)) $(WORKDIR)/bundle

EXPECTED_SHOT      := expected/macos/scene.png
IMGCMP             := ../build/imgcmp
SHOT_TOLERANCE     := 16
SHOT_MAX_DIFFERING := 64

$(IMGCMP): ../tools/imgcmp.c
	@mkdir -p $(dir $@)
	$(CC) -std=c11 -O2 -w -I$(ENGINE_EXT)/stb $< -o $@

# Runs one mode in a 640x360 window on the fixed frame clock and requires the PASS line and the
# screenshot file. $(1) = mode
define RUN_SHOT
	@rm -f $(WORKDIR)/shot_$(1).png
	@cd $(WORKDIR) && MTL_HUD_ENABLED=0 ARC_WINDOW_MAIN_DISPLAY=1 ARC_WINDOW_SIZE=640x360 ARC_HIGH_DPI=0 ARC_FIXED_FRAME_SECONDS=0.016 \
	  perl -e 'alarm 60; exec @ARGV' ../sprite_ui --mode $(1) > ../logs/run_$(1).log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_$(1).log").read_text("utf-8", errors="replace"); assert "[sprite-ui] PASS" in t, f"missing PASS marker in run_$(1).log:\n{t[-4000:]}"; assert "[FATAL]" not in t and "JS_ERROR" not in t, f"unexpected error in run_$(1).log:\n{t[-4000:]}"; assert pathlib.Path("$(WORKDIR)/shot_$(1).png").stat().st_size > 0'
endef

test: all $(IMGCMP)
	@echo "[sprite-ui] 1/3 the bundle holds no colony framework and the binary no splat..."
	@python3 -c 'import pathlib, subprocess; b = pathlib.Path("$(BUNDLE)").read_text("utf-8"); assert "TickScheduler" not in b and "IntVec3" not in b, "colony scripts leaked into the sprite-ui bundle"; syms = subprocess.check_output(["nm", "$(TARGET)"], text=True); assert "splat_render_offscreen" not in syms, "splat leaked into the sprite-ui binary"'
	@echo "[sprite-ui] 2/3 rendering rectangles, text and an ImGui window..."
	$(call RUN_SHOT,shot)
	@echo "[sprite-ui] 3/3 comparing with $(EXPECTED_SHOT)..."
	@$(IMGCMP) $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)
	@echo "[sprite-ui] ALL CHECKS PASSED"

# Renders the other colours; used once to see that the comparison can fail.
.PHONY: shot-alt
shot-alt: all $(IMGCMP)
	$(call RUN_SHOT,shot-alt)
	$(IMGCMP) $(WORKDIR)/shot_shot-alt.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)

# Replaces the expected image with the last capture. Look at the capture first.
bless-shot:
	@mkdir -p $(dir $(EXPECTED_SHOT))
	cp $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT)

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
