#!/bin/sh
# Fase 3: tradutor em linha de comando para o PC (gera o mesmo pure_a64.bin que o aparelho).
# Uso: CS=<libcapstone.a do host> CSINC=<include do capstone> build_atvrecomp.sh <saída>
cd "$(dirname "$0")" && ${CC:-gcc} -O2 -w -I"$CSINC" -I../../runtime atvrecomp.c xl.c xl_link.c xl_scan.c xl_pe.c xl_build.c \
  helpers.c x87_helpers.c misc_helpers.c "$CS" -lm -o "$1"
