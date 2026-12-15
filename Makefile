# Compila o protótipo no PC (Linux).
# Uso: make GEN=/caminho/para/codigo_gerado
GEN ?= build/gen
CC ?= gcc
OPT ?= -O1
CFLAGS = -std=gnu11 -g -Iruntime -fno-strict-aliasing -fwrapv
OBJDIR = build/obj

GEN_SRC = $(wildcard $(GEN)/part_*.c) $(GEN)/table.c
GEN_OBJ = $(patsubst $(GEN)/%.c,$(OBJDIR)/gen/%.o,$(GEN_SRC))
RT_SRC = runtime/rt.c runtime/imports.c runtime/d3d9_null.c runtime/input_null.c
RT_OBJ = $(patsubst runtime/%.c,$(OBJDIR)/rt/%.o,$(RT_SRC))

build/atv: $(GEN_OBJ) $(RT_OBJ)
	$(CC) -o $@ $^ -lm -lpthread

$(OBJDIR)/gen/%.o: $(GEN)/%.c runtime/cpu.h runtime/x86ops.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(OPT) -w -c $< -o $@

$(OBJDIR)/rt/%.o: runtime/%.c runtime/*.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -O2 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-restrict -Wno-stringop-overflow -c $< -o $@

clean:
	rm -rf build/obj build/atv
.PHONY: clean
