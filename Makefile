# Compila o protótipo no PC (Linux).
# Uso: make GENROOT=/pasta/com/gen_*  (gen = Pure.exe, gen_<dll> = DLLs do jogo)
GENROOT ?= build
CC ?= gcc
OPT ?= -O1
CFLAGS = -std=gnu11 -g -Iruntime -fno-strict-aliasing -fwrapv
OBJDIR = build/obj

GEN_DIRS = $(wildcard $(GENROOT)/gen $(GENROOT)/gen_*)
GEN_SRC = $(foreach d,$(GEN_DIRS),$(wildcard $(d)/part_*.c) $(d)/table.c)
GEN_OBJ = $(patsubst $(GENROOT)/%.c,$(OBJDIR)/%.o,$(GEN_SRC))
# D3D=null (nada é desenhado) ou D3D=dxvk (Direct3D 9 -> Vulkan via DXVK nativo)
D3D ?= null
DXVK_SRC ?= /tmp/dxvk
DXVK_BUILD ?= /tmp/dxvk-build
CXX ?= g++
RT_SRC = runtime/rt.c runtime/diag.c runtime/imports.c runtime/gemeos.c runtime/input_null.c runtime/hlsl_mini.c runtime/overrides.c runtime/gfxpatch.c runtime/perf.c runtime/voz.c runtime/net.c
RT_OBJ = $(patsubst runtime/%.c,$(OBJDIR)/rt/%.o,$(RT_SRC))
ifeq ($(D3D),dxvk)
D3D_OBJ = $(OBJDIR)/rt/d3d9_dxvk.o $(OBJDIR)/rt/input_pad.o $(OBJDIR)/rt/audio_winmm.o
D3D_LIBS = -L$(DXVK_BUILD)/src/d3d9 -ldxvk_d3d9 -Wl,-rpath,$(abspath $(DXVK_BUILD))/src/d3d9 -lSDL2 -lstdc++
else
D3D_OBJ = $(OBJDIR)/rt/d3d9_null.o
D3D_LIBS =
endif

build/atv: $(GEN_OBJ) $(RT_OBJ) $(D3D_OBJ)
	$(CC) -o $@ $^ -lm -lpthread $(D3D_LIBS)

$(OBJDIR)/rt/d3d9_dxvk.o: runtime/d3d9_dxvk.cpp runtime/*.h
	@mkdir -p $(dir $@)
	$(CXX) -std=c++17 -g -O2 -Iruntime -I$(DXVK_SRC)/include/native/directx -I$(DXVK_SRC)/include/native/windows -fno-strict-aliasing -Wall -Wno-unused-function -c $< -o $@

$(OBJDIR)/%.o: $(GENROOT)/%.c runtime/cpu.h runtime/x86ops.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OPT) -w -c $< -o $@

$(OBJDIR)/rt/%.o: runtime/%.c runtime/*.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -O2 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-restrict -Wno-stringop-overflow -c $< -o $@

clean:
	rm -rf build/obj build/atv
.PHONY: clean
