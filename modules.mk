# arc-engine module manifest.
#
# A consumer names the modules it wants and includes this file:
#
#   ENGINE_DIR  := external/arc-engine
#   ARC_MODULES := core gfx sprite2d text imgui input audio
#   include $(ENGINE_DIR)/modules.mk
#
# and gets back:
#
#   ARC_ENGINE_SOURCES      C sources to compile
#   ARC_ENGINE_CXX_SOURCES  C++ sources built with the consumer's ordinary C++ flags
#   ARC_ENGINE_OZZ_SOURCES  C++17 sources that need the ozz include directories (anim)
#   ARC_ENGINE_OZZ_INCLUDES the -I flags those sources need
#   ARC_ENGINE_PHYSICS_SOURCES   C++17 sources of the physics module (Jolt and the wrapper)
#   ARC_ENGINE_PHYSICS_CXXFLAGS  the complete flags those sources are compiled with
#   ARC_ENGINE_SHADERS      engine shader sources the selection compiles
#   ARC_ENGINE_SHADER_HEADERS  generated shader headers (only with ARC_SHADER_STAGE, see below)
#   ARC_ENGINE_SCRIPT_DIRS  directories under scripts/ to bundle, in load order
#   ARC_ENGINE_DEFINES      -DARC_MODULE_<NAME> for every selected module
#   ARC_MODULES_RESOLVED    the selection, in manifest order
#
# Selecting a module without the modules it depends on stops the build.
#
# Shader rules. A consumer that sets ARC_SHADER_STAGE before the include also
# gets the rules that build the selected modules' shader headers into that
# directory, which must be first on its include path:
#
#   ARC_SHADER_STAGE       directory for staged sources and generated headers
#   ARC_SHADER_SLANG       sokol-shdc --slang list (default metal_macos:hlsl5)
#   ARC_SPLAT_SLANG        the same for splat (default metal_macos:hlsl5:glsl300es)
#   ARC_USER_FRAGMENT      the consumer's user_fragment.glsl (default: the engine's stub)
#   ARC_SHADER_CORE_EXTRA  further files to stage beside shader_core.glsl
#   ARC_SPLAT_USER         the consumer's splat_user.glsl (default: the engine's stub)
#   SOKOL_SHDC             the compiler (default sokol-shdc)
#
# shader_core.glsl includes user_fragment.glsl and splat.glsl includes
# splat_user.glsl; the rules copy the engine file and the consumer's file side
# by side into ARC_SHADER_STAGE and compile the copy, so the engine tree is
# never written. ARC_SHADER_USERS_<header> lists, relative to src/ and without
# extension, the engine sources that include each header; a consumer makes the
# matching objects depend on it.
#
# What a selection controls today. The kernel still calls into the host side of
# gfx, text, imgui, input and audio by name, so their host sources
# (ARC_HOST_LINKED below) are compiled for every consumer. For those modules the
# selection decides the script bindings, the scripts and the defines. For the
# other modules (sprite2d, splat, anim, noise, scene3d, physics, net, headless) it decides every file;
# without sprite2d the renderer links an empty sprite batch. A module
# leaves ARC_HOST_LINKED when the kernel stops naming it.

ifndef ENGINE_DIR
$(error modules.mk: set ENGINE_DIR to the engine checkout before including this file)
endif
ifndef ARC_MODULES
$(error modules.mk: set ARC_MODULES, for example "core gfx input")
endif

ARC_SRC := $(ENGINE_DIR)/src
ARC_EXT := $(ENGINE_DIR)/external

ARC_ALL_MODULES := core gfx sprite2d text imgui input audio splat anim noise scene3d physics net colony headless
ARC_HOST_LINKED := gfx text imgui input audio

# --- dependencies -----------------------------------------------------------
ARC_DEPS_core     :=
ARC_DEPS_gfx      := core
ARC_DEPS_sprite2d := gfx
ARC_DEPS_text     := gfx
ARC_DEPS_imgui    := gfx
ARC_DEPS_input    := core
ARC_DEPS_audio    := core
ARC_DEPS_splat    := gfx
ARC_DEPS_anim     := gfx
ARC_DEPS_noise    := core
ARC_DEPS_colony   := core
ARC_DEPS_headless := core
ARC_DEPS_scene3d  := gfx
ARC_DEPS_physics  := core
ARC_DEPS_net      := core

# --- host sources (src/bedrock, src/types.c) --------------------------------
ARC_HOST_core := \
    $(ARC_SRC)/bedrock/engine_main.c \
    $(ARC_SRC)/bedrock/engine_asset.c \
    $(ARC_SRC)/bedrock/helpers.c \
    $(ARC_SRC)/bedrock/platform_path.c \
    $(ARC_SRC)/bedrock/stdin_reader.c \
    $(ARC_SRC)/bedrock/js_runtime.c \
    $(ARC_SRC)/bedrock/utils/utils.c \
    $(ARC_SRC)/bedrock/utils/shape.c \
    $(ARC_SRC)/bedrock/utils/dynstruct.c \
    $(ARC_SRC)/types.c
ARC_HOST_gfx := \
    $(ARC_SRC)/bedrock/gfx/graphics.c \
    $(ARC_SRC)/bedrock/gfx/mesh.c \
    $(ARC_SRC)/bedrock/gfx/material.c \
    $(ARC_SRC)/bedrock/gfx/pipeline_cache.c \
    $(ARC_SRC)/bedrock/gfx/render.c \
    $(ARC_SRC)/bedrock/gfx/camera.c \
    $(ARC_SRC)/bedrock/gfx/render_diagnostics.c
ARC_HOST_sprite2d := \
    $(ARC_SRC)/bedrock/gfx/sprite_batch.c \
    $(ARC_SRC)/bedrock/gfx/draw.c \
    $(ARC_SRC)/bedrock/gfx/text.c \
    $(ARC_SRC)/bedrock/bridge/command_buffer.c
# Compiled in place of the sprite batch when sprite2d is not selected.
ARC_HOST_no_sprite2d := \
    $(ARC_SRC)/bedrock/gfx/sprite_batch_none.c
ARC_HOST_text := \
    $(ARC_SRC)/bedrock/gfx/font_manager.c \
    $(ARC_SRC)/bedrock/gfx/sdf_text_pipeline.c
ARC_HOST_imgui :=
ARC_HOST_input := \
    $(ARC_SRC)/bedrock/input/input.c
ARC_HOST_audio := \
    $(ARC_SRC)/bedrock/sound/sound_miniaudio.c \
    $(ARC_SRC)/bedrock/sound/miniaudio_impl.c
ARC_HOST_splat := \
    $(ARC_SRC)/bedrock/splat/artsurface.c \
    $(ARC_SRC)/bedrock/splat/artmesh.c \
    $(ARC_SRC)/bedrock/splat/splat.c
ARC_HOST_anim := \
    $(ARC_SRC)/bedrock/utils/walk_ik.c
ARC_HOST_noise := \
    $(ARC_SRC)/bedrock/noise/noise.c
ARC_HOST_colony :=
ARC_HOST_net := \
    $(ARC_SRC)/bedrock/net/net.c
ARC_HOST_scene3d := \
    $(ARC_SRC)/bedrock/scene3d/scene3d.c
ARC_HOST_headless := \
    $(ARC_SRC)/bedrock/engine_headless.c

# --- script bindings (src/bindings) -----------------------------------------
ARC_BIND_core := \
    $(ARC_SRC)/bindings/engine_bindings.c \
    $(ARC_SRC)/bindings/diag_bindings.c \
    $(ARC_SRC)/bindings/loader_buffer.c \
    $(ARC_SRC)/bindings/common_bindings.c
ARC_BIND_gfx := \
    $(ARC_SRC)/bindings/graphics_bindings.c \
    $(ARC_SRC)/bindings/unified_mesh.c
ARC_BIND_sprite2d := \
    $(ARC_SRC)/bindings/draw_bindings.c \
    $(ARC_SRC)/bindings/batch.c
ARC_BIND_text := \
    $(ARC_SRC)/bindings/font_bindings.c
ARC_BIND_imgui := \
    $(ARC_SRC)/bindings/imgui_bindings.c
ARC_BIND_input := \
    $(ARC_SRC)/bindings/input_bindings.c
ARC_BIND_audio := \
    $(ARC_SRC)/bindings/audio_bindings.c
ARC_BIND_scene3d := \
    $(ARC_SRC)/bindings/scene3d_bindings.c
ARC_BIND_physics := \
    $(ARC_SRC)/bindings/physics_bindings.c
ARC_BIND_net := \
    $(ARC_SRC)/bindings/net_bindings.c

# --- C++ --------------------------------------------------------------------
ARC_CXX_imgui := \
    $(ARC_EXT)/cimgui/cimgui.cpp \
    $(ARC_EXT)/cimgui/imgui/imgui.cpp \
    $(ARC_EXT)/cimgui/imgui/imgui_draw.cpp \
    $(ARC_EXT)/cimgui/imgui/imgui_tables.cpp \
    $(ARC_EXT)/cimgui/imgui/imgui_widgets.cpp \
    $(ARC_EXT)/cimgui/imgui/imgui_demo.cpp \
    $(ARC_SRC)/bedrock/gfx/simgui_impl.cpp

ARC_OZZ_DIR := $(ARC_EXT)/ozz-animation
ARC_OZZ_anim := \
    $(ARC_OZZ_DIR)/src/animation/runtime/animation.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/animation_utils.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/blending_job.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/local_to_model_job.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/sampling_job.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/skeleton.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/skeleton_utils.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/track.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/track_sampling_job.cc \
    $(ARC_OZZ_DIR)/src/animation/runtime/track_triggering_job.cc \
    $(ARC_OZZ_DIR)/src/base/io/archive.cc \
    $(ARC_OZZ_DIR)/src/base/io/stream.cc \
    $(ARC_OZZ_DIR)/src/base/maths/box.cc \
    $(ARC_OZZ_DIR)/src/base/maths/math_archive.cc \
    $(ARC_OZZ_DIR)/src/base/maths/simd_math.cc \
    $(ARC_OZZ_DIR)/src/base/maths/simd_math_archive.cc \
    $(ARC_OZZ_DIR)/src/base/maths/soa_math_archive.cc \
    $(ARC_OZZ_DIR)/src/base/memory/allocator.cc \
    $(ARC_OZZ_DIR)/src/base/containers/string_archive.cc \
    $(ARC_OZZ_DIR)/src/base/encode/group_varint.cc \
    $(ARC_OZZ_DIR)/src/base/log.cc \
    $(ARC_OZZ_DIR)/src/base/platform.cc \
    $(ARC_OZZ_DIR)/samples/framework/mesh.cc \
    $(ARC_SRC)/bedrock/ozz/ozzutil.cc

# physics: Jolt (external/JoltPhysics) and the engine's wrapper around it. All
# of it is C++17 and must be compiled with ARC_ENGINE_PHYSICS_CXXFLAGS: Jolt's
# headers change layout with its defines, so library and wrapper share one set.
ARC_JOLT_DIR := $(ARC_EXT)/JoltPhysics
include $(ARC_EXT)/jolt_sources.mk
ARC_PHYSICS_physics := $(ARC_JOLT_SOURCES) $(ARC_SRC)/bedrock/physics/physics.cpp

# --- shaders ----------------------------------------------------------------
ARC_SHADER_gfx   := $(ARC_SRC)/shader/shader_core.glsl $(ARC_SRC)/shader/shader_utils.glsl
ARC_SHADER_text  := $(ARC_SRC)/shader/sdftext.glsl
ARC_SHADER_splat := $(ARC_SRC)/shader/splat.glsl
ARC_SHADER_anim  := $(ARC_SRC)/shader/skinned.glsl
ARC_SHADER_scene3d := $(ARC_SRC)/shader/scene3d.glsl

# --- scripts (directories under scripts/, bundled in this order) ------------
ARC_SCRIPTS_core     := bedrock config
ARC_SCRIPTS_sprite2d := render
ARC_SCRIPTS_colony   := colony
ARC_SCRIPT_ORDER     := bedrock render colony config

ARC_UPPER_core := CORE
ARC_UPPER_gfx := GFX
ARC_UPPER_sprite2d := SPRITE2D
ARC_UPPER_text := TEXT
ARC_UPPER_imgui := IMGUI
ARC_UPPER_input := INPUT
ARC_UPPER_audio := AUDIO
ARC_UPPER_splat := SPLAT
ARC_UPPER_anim := ANIM
ARC_UPPER_noise := NOISE
ARC_UPPER_colony := COLONY
ARC_UPPER_headless := HEADLESS
ARC_UPPER_scene3d := SCENE3D
ARC_UPPER_physics := PHYSICS
ARC_UPPER_net := NET

# --- resolution -------------------------------------------------------------
ARC_UNKNOWN_MODULES := $(filter-out $(ARC_ALL_MODULES),$(ARC_MODULES))
ifneq ($(strip $(ARC_UNKNOWN_MODULES)),)
$(error modules.mk: unknown module(s): $(ARC_UNKNOWN_MODULES). Known: $(ARC_ALL_MODULES))
endif
ifeq ($(filter core,$(ARC_MODULES)),)
$(error modules.mk: ARC_MODULES must include core)
endif
$(foreach m,$(ARC_MODULES),$(foreach d,$(ARC_DEPS_$(m)),$(if $(filter $(d),$(ARC_MODULES)),,\
  $(error modules.mk: module "$(m)" needs module "$(d)", which ARC_MODULES does not select))))

ARC_MODULES_RESOLVED := $(filter $(ARC_MODULES),$(ARC_ALL_MODULES))
ARC_HOST_MODULES     := $(filter $(ARC_MODULES) $(ARC_HOST_LINKED),$(ARC_ALL_MODULES))

ARC_ENGINE_SOURCES     := $(foreach m,$(ARC_HOST_MODULES),$(ARC_HOST_$(m))) \
                          $(if $(filter sprite2d,$(ARC_HOST_MODULES)),,$(ARC_HOST_no_sprite2d)) \
                          $(foreach m,$(ARC_MODULES_RESOLVED),$(ARC_BIND_$(m)))
ARC_ENGINE_CXX_SOURCES := $(foreach m,$(ARC_HOST_MODULES),$(ARC_CXX_$(m)))
ARC_ENGINE_OZZ_SOURCES := $(foreach m,$(ARC_MODULES_RESOLVED),$(ARC_OZZ_$(m)))
ARC_ENGINE_PHYSICS_SOURCES  := $(foreach m,$(ARC_MODULES_RESOLVED),$(ARC_PHYSICS_$(m)))
ARC_ENGINE_PHYSICS_CXXFLAGS := -std=c++17 -O2 -DNDEBUG -fno-exceptions -fno-rtti -I$(ARC_JOLT_DIR) -I$(ARC_SRC)
ARC_ENGINE_OZZ_INCLUDES := -I$(ARC_OZZ_DIR)/include -I$(ARC_OZZ_DIR)/src -I$(ARC_OZZ_DIR)/samples
ARC_ENGINE_SHADERS     := $(foreach m,$(ARC_HOST_MODULES),$(ARC_SHADER_$(m)))
ARC_ENGINE_SCRIPT_DIRS := $(filter $(foreach m,$(ARC_MODULES_RESOLVED),$(ARC_SCRIPTS_$(m))),$(ARC_SCRIPT_ORDER))
ARC_ENGINE_DEFINES     := $(foreach m,$(ARC_MODULES_RESOLVED),-DARC_MODULE_$(ARC_UPPER_$(m)))

# --- shader rules (only with ARC_SHADER_STAGE) ------------------------------
ARC_SHADER_USERS_generated := bedrock/gfx/render bedrock/gfx/graphics bedrock/gfx/pipeline_cache \
                              $(if $(filter gfx,$(ARC_MODULES_RESOLVED)),bindings/unified_mesh) \
                              $(if $(filter sprite2d,$(ARC_MODULES_RESOLVED)),bindings/batch bedrock/gfx/sprite_batch)
ARC_SHADER_USERS_sdftext   := bedrock/gfx/sdf_text_pipeline
ARC_SHADER_USERS_skinned   := bedrock/ozz/ozzutil
ARC_SHADER_USERS_splat     := bedrock/splat/splat bedrock/splat/artmesh bedrock/splat/artsurface
ARC_SHADER_USERS_scene3d   := bedrock/scene3d/scene3d

ifdef ARC_SHADER_STAGE
SOKOL_SHDC            ?= sokol-shdc
ARC_SHADER_SLANG      ?= metal_macos:hlsl5
ARC_SPLAT_SLANG       ?= metal_macos:hlsl5:glsl300es
ARC_USER_FRAGMENT     ?= $(ARC_SRC)/shader/user_fragment.glsl
ARC_SHADER_CORE_EXTRA ?=
ARC_SPLAT_USER        ?= $(ARC_SRC)/shader/splat_user.glsl

# The rules below must not become the consumer's default goal.
ARC_SAVED_DEFAULT_GOAL := $(.DEFAULT_GOAL)

ARC_GENERATED_SHADER := $(ARC_SHADER_STAGE)/generated_shader.h
ARC_SDFTEXT_SHADER   := $(ARC_SHADER_STAGE)/sdftext_shader.h
ARC_SKINNED_SHADER   := $(ARC_SHADER_STAGE)/skinned_shader.h
ARC_SPLAT_SHADER     := $(ARC_SHADER_STAGE)/splat_shader.h
ARC_SCENE3D_SHADER   := $(ARC_SHADER_STAGE)/scene3d_shader.h

ARC_ENGINE_SHADER_HEADERS := \
    $(if $(filter gfx,$(ARC_HOST_MODULES)),$(ARC_GENERATED_SHADER)) \
    $(if $(filter text,$(ARC_HOST_MODULES)),$(ARC_SDFTEXT_SHADER)) \
    $(if $(filter anim,$(ARC_HOST_MODULES)),$(ARC_SKINNED_SHADER)) \
    $(if $(filter splat,$(ARC_HOST_MODULES)),$(ARC_SPLAT_SHADER)) \
    $(if $(filter scene3d,$(ARC_HOST_MODULES)),$(ARC_SCENE3D_SHADER))

# Each header is also copied to where the engine sources that use a
# directory-qualified include expect it (bedrock/gfx/, bedrock/ozz/).
$(ARC_GENERATED_SHADER): $(ARC_SRC)/shader/shader_core.glsl $(ARC_USER_FRAGMENT) $(ARC_SHADER_CORE_EXTRA) $(ARC_SRC)/shader/shader_utils.glsl
	@mkdir -p $(ARC_SHADER_STAGE) $(ARC_SHADER_STAGE)/bedrock/gfx
	cp $(ARC_USER_FRAGMENT) $(ARC_SHADER_STAGE)/user_fragment.glsl
	$(if $(strip $(ARC_SHADER_CORE_EXTRA)),cp $(ARC_SHADER_CORE_EXTRA) $(ARC_SHADER_STAGE)/)
	cp $(ARC_SRC)/shader/shader_utils.glsl $(ARC_SHADER_STAGE)/shader_utils.glsl
	grep -v "@header" $(ARC_SRC)/shader/shader_core.glsl > $(ARC_SHADER_STAGE)/_shader_core_c.glsl
	$(SOKOL_SHDC) --input $(ARC_SHADER_STAGE)/_shader_core_c.glsl --output $(ARC_GENERATED_SHADER) --slang $(ARC_SHADER_SLANG) --format sokol
	cp $(ARC_GENERATED_SHADER) $(ARC_SHADER_STAGE)/bedrock/gfx/generated_shader.h

$(ARC_SDFTEXT_SHADER): $(ARC_SRC)/shader/sdftext.glsl
	@mkdir -p $(ARC_SHADER_STAGE) $(ARC_SHADER_STAGE)/bedrock/gfx
	$(SOKOL_SHDC) --input $(ARC_SRC)/shader/sdftext.glsl --output $(ARC_SDFTEXT_SHADER) --slang $(ARC_SHADER_SLANG) --format sokol
	cp $(ARC_SDFTEXT_SHADER) $(ARC_SHADER_STAGE)/bedrock/gfx/sdftext_shader.h

$(ARC_SKINNED_SHADER): $(ARC_SRC)/shader/skinned.glsl
	@mkdir -p $(ARC_SHADER_STAGE) $(ARC_SHADER_STAGE)/bedrock/ozz
	$(SOKOL_SHDC) --input $(ARC_SRC)/shader/skinned.glsl --output $(ARC_SKINNED_SHADER) --slang $(ARC_SHADER_SLANG) --format sokol
	cp $(ARC_SKINNED_SHADER) $(ARC_SHADER_STAGE)/bedrock/ozz/skinned_shader.h

$(ARC_SPLAT_SHADER): $(ARC_SRC)/shader/splat.glsl $(ARC_SPLAT_USER)
	@mkdir -p $(ARC_SHADER_STAGE)
	cp $(ARC_SRC)/shader/splat.glsl $(ARC_SHADER_STAGE)/splat.glsl
	cp $(ARC_SPLAT_USER) $(ARC_SHADER_STAGE)/splat_user.glsl
	$(SOKOL_SHDC) --input $(ARC_SHADER_STAGE)/splat.glsl --output $(ARC_SPLAT_SHADER) --slang $(ARC_SPLAT_SLANG) --format sokol

$(ARC_SCENE3D_SHADER): $(ARC_SRC)/shader/scene3d.glsl
	@mkdir -p $(ARC_SHADER_STAGE)
	$(SOKOL_SHDC) --input $(ARC_SRC)/shader/scene3d.glsl --output $(ARC_SCENE3D_SHADER) --slang $(ARC_SHADER_SLANG) --format sokol

.DEFAULT_GOAL := $(ARC_SAVED_DEFAULT_GOAL)
endif
