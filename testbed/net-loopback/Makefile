# net-loopback — the net module without a window (core + net + headless): a listener and two
# connections over 127.0.0.1 exchange 10,000 packets each way per connection; every packet must
# arrive whole, unchanged and in order, and a close on one side must be reported on the other.

ENGINE_DIR := ../..
ENGINE_SRC := $(ENGINE_DIR)/src
ENGINE_EXT := $(ENGINE_DIR)/external

SHELL := /bin/bash
ifneq ($(shell uname -s),Darwin)
$(error net-loopback currently targets the macOS headless host)
endif

BUILD_DIR   := build
OBJ_DIR     := $(BUILD_DIR)/obj
WORKDIR     := $(BUILD_DIR)/workdir
LOG_DIR     := $(BUILD_DIR)/logs
JTASK_BUILD := $(abspath $(BUILD_DIR)/jtask)
JTASK_LIB   := $(JTASK_BUILD)/lib/libjtask.a
TARGET      := $(BUILD_DIR)/net_loopback
BUNDLE      := $(BUILD_DIR)/game_service.js

ARC_MODULES      := core net headless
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

PROJECT_SCRIPTS := scripts/game/net/00_net_loopback.ts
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
	@cd $(WORKDIR) && ARC_HEADLESS_HZ=1000 perl -e 'alarm 120; exec @ARGV' ../net_loopback > ../logs/run.log 2>&1 < /dev/null; \
	  rc=$$?; grep -h '\[net-loopback\] PASS\|\[net-loopback\] FAIL' ../logs/run.log; exit $$rc
	@echo "[net-loopback] ALL CHECKS PASSED"

clean:
	rm -rf $(BUILD_DIR)

-include $(OBJECTS:.o=.d)
