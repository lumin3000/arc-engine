# scene3d — the scene3d module on its own (core + gfx + scene3d): instanced boxes under a
# perspective camera with a sun and one shadow map, in a Metal window.
#   make test         scene3d-basic: one screenshot compared with the image under expected/
#   make test-stress  scene3d-stress: 100,000 boxes in view, prints the frame interval
ENGINE_DIR := ../..
ENGINE_SRC := $(ENGINE_DIR)/src
ENGINE_EXT := $(ENGINE_DIR)/external

SHELL := /bin/bash
ifneq ($(shell uname -s),Darwin)
$(error scene3d currently targets macOS)
endif

BUILD_DIR   := build
OBJ_DIR     := $(BUILD_DIR)/obj
WORKDIR     := $(BUILD_DIR)/workdir
LOG_DIR     := $(BUILD_DIR)/logs
JTASK_BUILD := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB   := $(JTASK_BUILD)/lib/libjtask.a
TARGET      := $(BUILD_DIR)/scene3d_bed
BUNDLE      := $(BUILD_DIR)/game_service.js

ARC_MODULES      := core gfx scene3d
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

$(OBJECTS): Makefile $(ENGINE_DIR)/modules.mk

all: $(TARGET) $(BUNDLE) workdir

$(JTASK_LIB): $(wildcard $(ENGINE_EXT)/jtask/src/*.[ch]) $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)
	@$(MAKE) -C $(ENGINE_EXT)/jtask MODE=checked BUILD_DIR=$(JTASK_BUILD) $(JTASK_LIB)

$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_generated)): $(ARC_GENERATED_SHADER)
$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_sdftext)): $(ARC_SDFTEXT_SHADER)
$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_scene3d)): $(ARC_SCENE3D_SHADER)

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

PROJECT_SCRIPTS := scripts/game/scene/00_scene3d.ts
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
	  perl -e 'alarm 60; exec @ARGV' ../scene3d_bed --mode $(1) > ../logs/run_$(1).log 2>&1
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run_$(1).log").read_text("utf-8", errors="replace"); assert "[scene3d] PASS" in t, f"missing PASS marker in run_$(1).log:\n{t[-4000:]}"; assert "[FATAL]" not in t and "JS_ERROR" not in t, f"unexpected error in run_$(1).log:\n{t[-4000:]}"; assert pathlib.Path("$(WORKDIR)/shot_$(1).png").stat().st_size > 0'
endef

test: all $(IMGCMP)
	@echo "[scene3d] 1/2 rendering boxes, sun and shadows..."
	$(call RUN_SHOT,shot)
	@echo "[scene3d] 2/2 comparing with $(EXPECTED_SHOT)..."
	@$(IMGCMP) $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)
	@echo "[scene3d] ALL CHECKS PASSED"

# Renders with the sun on the other side; used once to see that the comparison can fail.
.PHONY: shot-alt
shot-alt: all $(IMGCMP)
	$(call RUN_SHOT,shot-alt)
	$(IMGCMP) $(WORKDIR)/shot_shot-alt.png $(EXPECTED_SHOT) $(SHOT_TOLERANCE) $(SHOT_MAX_DIFFERING)

# 100,000 boxes on the wall clock (no fixed frame clock: the figure is the point).
.PHONY: test-stress
test-stress: all
	@cd $(WORKDIR) && MTL_HUD_ENABLED=0 ARC_WINDOW_MAIN_DISPLAY=1 ARC_WINDOW_SIZE=1280x720 ARC_HIGH_DPI=0 \
	  perl -e 'alarm 120; exec @ARGV' ../scene3d_bed --mode stress > ../logs/run_stress.log 2>&1
	@grep '\[scene3d\] PASS stress' $(LOG_DIR)/run_stress.log

# Replaces the expected image with the last capture. Look at the capture first.
bless-shot:
	@mkdir -p $(dir $(EXPECTED_SHOT))
	cp $(WORKDIR)/shot_shot.png $(EXPECTED_SHOT)

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
