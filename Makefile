# Convenience wrapper Makefile for Rolly Mouse.
# For explicit dependency-controlled builds see scripts/build_*.sh and CMakeLists.txt.

SHELL := /bin/bash
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
RAYLIB_DIR ?= $(firstword $(wildcard $(ROOT)/third_party/raylib-5.5_linux_amd64 /home/user/raylib/raylib-5.5_linux_amd64))
RAYLIB_WIN_DIR ?= $(firstword $(wildcard $(ROOT)/third_party/raylib-5.5_win64_mingw-w64))
BUILD_DIR := $(ROOT)/build_linux
WIN_BUILD_DIR := $(ROOT)/build_win

UNITS := main player level materials textures mesh_builder audio ui sys_input baked_res
PNGS := cheese_face cheese_face_n cheese_band cheese_band_n plank plank_n dark_wood rind rind_n icons icons_n fur fur_n
CXXFLAGS := -O2 -std=c++17 -Wno-missing-field-initializers -MMD -MP
WIN_CXX := x86_64-w64-mingw32-g++
WIN_LD := x86_64-w64-mingw32-ld
WIN_WINDRES := x86_64-w64-mingw32-windres

LINUX_OBJS := $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(UNITS))) $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(addprefix res_,$(PNGS))))
WIN_OBJS := $(addprefix $(WIN_BUILD_DIR)/,$(addsuffix .o,$(UNITS))) $(addprefix $(WIN_BUILD_DIR)/,$(addsuffix .o,$(addprefix res_,$(PNGS)))) $(WIN_BUILD_DIR)/icon_res.o

.PHONY: all linux test windows clean
all: linux

$(BUILD_DIR) $(WIN_BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/%.o: src/%.cpp | $(BUILD_DIR)
	g++ $(CXXFLAGS) -Isrc -I$(RAYLIB_DIR)/include -c $< -o $@

$(BUILD_DIR)/res_%.o: baked_assets/%.png | $(BUILD_DIR)
	ld -r -b binary $< -o $@

$(BUILD_DIR)/rolly_mouse: $(LINUX_OBJS)
	@test -n "$(RAYLIB_DIR)" || { echo "Set RAYLIB_DIR=/path/to/raylib-5.5_linux_amd64"; exit 1; }
	g++ $(LINUX_OBJS) -o $@ $(RAYLIB_DIR)/lib/libraylib.a -lGL -lm -lpthread -ldl -lrt -lX11

linux: $(BUILD_DIR)/rolly_mouse

test: linux
	./$(BUILD_DIR)/rolly_mouse --selftest

$(WIN_BUILD_DIR)/%.o: src/%.cpp | $(WIN_BUILD_DIR)
	@test -n "$(RAYLIB_WIN_DIR)" || { echo "Set RAYLIB_WIN_DIR=/path/to/raylib-5.5_win64_mingw-w64"; exit 1; }
	$(WIN_CXX) $(CXXFLAGS) -Isrc -I$(RAYLIB_WIN_DIR)/include -c $< -o $@

$(WIN_BUILD_DIR)/res_%.o: baked_assets/%.png | $(WIN_BUILD_DIR)
	$(WIN_LD) -r -b binary $< -o $@

$(WIN_BUILD_DIR)/icon_res.o: icon.rc icon.ico | $(WIN_BUILD_DIR)
	$(WIN_WINDRES) icon.rc -O coff -o $@

$(ROOT)/dist/奶酪轮上的小鼠.exe: $(WIN_OBJS)
	@mkdir -p $(ROOT)/dist
	$(WIN_CXX) -mwindows -static -static-libgcc -static-libstdc++ $(WIN_OBJS) -o $@ $(RAYLIB_WIN_DIR)/lib/libraylib.a -lopengl32 -lgdi32 -lwinmm -limm32 -luser32 -lkernel32 -lshell32

windows: $(ROOT)/dist/奶酪轮上的小鼠.exe

clean:
	rm -rf $(BUILD_DIR) $(WIN_BUILD_DIR) $(ROOT)/build_cmake $(ROOT)/dist

-include $(wildcard $(BUILD_DIR)/*.d) $(wildcard $(WIN_BUILD_DIR)/*.d)
