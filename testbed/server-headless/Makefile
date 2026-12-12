# server-headless — a server host (core + physics + headless, Engine_Config.server_mode): no
# renderer and no audio are initialised, and the simulation runs in fixed steps handed out by
# the host. `make test` runs 10,000 steps on the fixed frame clock and requires that the
# renderer was never set up and that no graphics binding exists in script.

ENGINE_DIR := ../..
ENGINE_SRC := $(ENGINE_DIR)/src
ENGINE_EXT := $(ENGINE_DIR)/external

SHELL := /bin/bash
ifneq ($(shell uname -s),Darwin)
$(error server-headless currently targets the macOS headless host)
endif

BUILD_DIR   := build
OBJ_DIR     := $(BUILD_DIR)/obj
WORKDIR     := $(BUILD_DIR)/workdir
LOG_DIR     := $(BUILD_DIR)/logs
JTASK_BUILD := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB   := $(JTASK_BUILD)/lib/libjtask.a
TARGET      := $(BUILD_DIR)/server_headless
BUNDLE      := $(BUILD_DIR)/game_service.js

ARC_MODULES      := core physics headless
ARC_SHADER_STAGE := $(BUILD_DIR)/shader_gen
include $(ENGINE_DIR)/modules.mk

CC  := clang
CXX := clang++

HOST_FLAGS := -DSOKOL_DUMMY_BACKEND -DARC_HEADLESS -DSOKOL_IMGUI_NO_SOKOL_APP \
              -DMA_ENABLE_ONLY_SPECIFIC_BACKENDS -DMA_ENABLE_NULL
INCLUDES   := -I$(ARC_SHADER_STAGE) -Isrc -I$(ENGINE_SRC) \
              -I$(ENGINE_EXT)/sokol -I$(ENGINE_EXT)/sokol/c -I$(ENGINE_EXT)/stb \
              -I$(ENGINE_EXT)/jtask/src -I$(ENGINE_EXT)/quickjs \
              -I$(ENGINE_EXT)/jtask/compat -I$(ENGINE_EXT)/ltask/src \
              -I$(ENGINE_EXT)/cimgui -I$(ENGINE_EXT)/cimgui/imgui
CFLAGS     := -std=c11 -Wall -Wextra -O2 -g -Wno-unused-parameter -Wno-missing-field-initializers \
              $(HOST_FLAGS) $(ARC_ENGINE_DEFINES) $(INCLUDES)
CXXFLAGS   := -std=c++11 -O2 -g -Wno-unused-parameter $(HOST_FLAGS) $(INCLUDES)
LDFLAGS    := -lpthread -lm

ENGINE_OBJS := $(patsubst $(ENGINE_SRC)/%.c,$(OBJ_DIR)/engine/%.o,$(ARC_ENGINE_SOURCES))
CXX_OBJS    := $(patsubst $(ENGINE_DIR)/%.cpp,$(OBJ_DIR)/cxx/%.o,$(ARC_ENGINE_CXX_SOURCES))
PHYS_OBJS   := $(patsubst $(ENGINE_DIR)/%.cpp,$(OBJ_DIR)/physics/%.o,$(ARC_ENGINE_PHYSICS_SOURCES))
SOKOL_OBJS  := $(patsubst %,$(OBJ_DIR)/sokol/sokol_%.o,gfx log)
OBJECTS     := $(ENGINE_OBJS) $(OBJ_DIR)/app/main.o $(CXX_OBJS) $(PHYS_OBJS) $(SOKOL_OBJS)

.PHONY: all test clean workdir

$(OBJECTS): Makefile $(ENGINE_DIR)/modules.mk

all: $(TARGET) $(BUNDLE) workdir

$(JTASK_LIB): $(wildcard $(ENGINE_EXT)/jtask/src/*.[ch]) $(wildcard $(ENGINE_EXT)/jtask/compat/*.c)
	@$(MAKE) -C $(ENGINE_EXT)/jtask MODE=checked BUILD_DIR=$(JTASK_BUILD) $(JTASK_LIB)

$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_generated)): $(ARC_GENERATED_SHADER)
$(patsubst %,$(OBJ_DIR)/engine/%.o,$(ARC_SHADER_USERS_sdftext)): $(ARC_SDFTEXT_SHADER)

$(OBJ_DIR)/engine/%.o: $(ENGINE_SRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/app/main.o: src/main.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/cxx/%.o: $(ENGINE_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/physics/%.o: $(ENGINE_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(ARC_ENGINE_PHYSICS_CXXFLAGS) -g -MMD -MP -c $< -o $@

$(OBJ_DIR)/sokol/%.o: $(ENGINE_EXT)/sokol/c/%.c $(ENGINE_EXT)/sokol/c/%.h
	@mkdir -p $(dir $@)
	$(CC) -c -x objective-c -std=c11 -O2 -DIMPL -DSOKOL_DUMMY_BACKEND -I$(ENGINE_EXT)/sokol/c $< -o $@

$(TARGET): $(JTASK_LIB) $(OBJECTS)
	$(CXX) $(OBJECTS) $(JTASK_LIB) -o $@ $(LDFLAGS)

PROJECT_SCRIPTS := scripts/game/server/00_server_headless.ts
$(BUNDLE): ../tools/bundle.mjs $(PROJECT_SCRIPTS) $(ENGINE_DIR)/scripts/rt/render_service.js \
           $(foreach d,$(ARC_ENGINE_SCRIPT_DIRS),$(wildcard $(ENGINE_DIR)/scripts/$(d)/*.ts))
	@node --no-warnings ../tools/bundle.mjs $(ENGINE_DIR)/scripts "$(ARC_ENGINE_SCRIPT_DIRS)" $(BUNDLE) $(PROJECT_SCRIPTS)

workdir: $(BUNDLE)
	@mkdir -p $(WORKDIR)/res/fonts $(LOG_DIR)
	@cp -f $(ENGINE_EXT)/cimgui/imgui/misc/fonts/DroidSans.ttf $(WORKDIR)/res/fonts/LiberationSans.ttf
	@ln -sfn $(abspath $(ENGINE_EXT)) $(WORKDIR)/external
	@ln -sfn $(abspath $(ENGINE_DIR)/scripts/rt) $(WORKDIR)/engine_rt
	@ln -sfn $(abspath scripts) $(WORKDIR)/scripts
	@ln -sfn $(abspath $(BUILD_DIR)) $(WORKDIR)/bundle

test: all
	@cd $(WORKDIR) && ARC_FIXED_FRAME_SECONDS=0.016 ARC_HEADLESS_HZ=1000 perl -e 'alarm 120; exec @ARGV' ../server_headless > ../logs/run.log 2>&1 < /dev/null
	@grep -h '\[server-headless\] PASS\|renderer_initialised\|server mode' $(LOG_DIR)/run.log
	@python3 -c 'import pathlib; t = pathlib.Path("$(LOG_DIR)/run.log").read_text("utf-8", errors="replace"); assert "[server-headless] PASS steps=10000" in t, t[-3000:]; assert "renderer_initialised=0" in t, "the renderer was set up"; assert "[engine] server mode: no renderer, no audio" in t'
	@echo "[server-headless] ALL CHECKS PASSED"

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
