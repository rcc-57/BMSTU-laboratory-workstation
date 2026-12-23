# ==============================================================================
# Makefile для автономного проекта LCARD_RUN (L-Card E-502 + примеры лабораторных)
# ==============================================================================
# Сборка всех программ (стенд + автотесты + 6 примеров):
#   make
#
# Отдельные цели:
#   make examples   — собрать только 6 примеров в папку bin/
#   make stand      — собрать stand_cli.exe, stand_gui.exe и test_stand.exe
#   make test       — собрать и запустить автотесты
#   make clean      — удалить скомпилированные .exe и временные CSV
# ==============================================================================

CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -Werror -O2 -Ilibs
LDFLAGS ?= -lm

ifeq ($(OS),Windows_NT)
  EXE      := .exe
  GUI_LIBS := -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -mwindows
  MKDIR_P  := powershell -NoProfile -Command "New-Item -ItemType Directory -Force -Path bin | Out-Null"
  RM_BIN   := powershell -NoProfile -Command "Remove-Item -Force -ErrorAction SilentlyContinue bin\*.exe, *.csv"
else
  EXE      :=
  GUI_LIBS :=
  MKDIR_P  := mkdir -p bin
  RM_BIN   := rm -f bin/* *.csv
endif

CORE_SRCS   := libs/e502_ctrl.c libs/e502_sim.c
LAB_SRCS    := $(CORE_SRCS) libs/lab_electrode.c
SIMPLE_SRCS := libs/lcard_simple.c $(LAB_SRCS)
UI_SRCS     := libs/lab_ui.c

EXAMPLES := \
	bin/ex00_simple_start$(EXE) \
	bin/ex00_simple_electrodes$(EXE) \
	bin/ex01_quickstart_channels$(EXE) \
	bin/ex02_lab_noise_and_drift$(EXE) \
	bin/ex03_lab_noise_spectrum$(EXE) \
	bin/ex04_lab_re_ce_two_freq$(EXE) \
	bin/ex05_lab_afc_pfc_sweep$(EXE) \
	bin/ex06_lab_electrode_series$(EXE)

ifeq ($(OS),Windows_NT)
  EXAMPLES += \
	bin/ex07_lab_ui_electrodes$(EXE) \
	bin/ex08_ui_template$(EXE)
endif

STAND_BINS := \
	bin/stand_cli$(EXE) \
	bin/test_stand$(EXE)

ifeq ($(OS),Windows_NT)
  STAND_BINS += bin/stand_gui$(EXE)
endif

.PHONY: all examples stand test clean dirs

all: dirs stand examples

dirs:
	@$(MKDIR_P)

stand: dirs $(STAND_BINS)

examples: dirs $(EXAMPLES)

bin/stand_cli$(EXE): src/main_cli.c $(CORE_SRCS) libs/e502_ctrl.h libs/e502_sim.h
	$(CC) $(CFLAGS) src/main_cli.c $(CORE_SRCS) $(LDFLAGS) -o $@

bin/stand_gui$(EXE): src/main_gui.c $(CORE_SRCS) libs/e502_ctrl.h libs/e502_sim.h
	$(CC) $(CFLAGS) src/main_gui.c $(CORE_SRCS) $(GUI_LIBS) $(LDFLAGS) -o $@

bin/test_stand$(EXE): src/test_stand.c $(CORE_SRCS) libs/e502_ctrl.h libs/e502_sim.h
	$(CC) $(CFLAGS) src/test_stand.c $(CORE_SRCS) $(LDFLAGS) -o $@

bin/ex00_%$(EXE): example/ex00_%.c $(SIMPLE_SRCS) libs/lcard_simple.h libs/e502_ctrl.h libs/lab_electrode.h
	$(CC) $(CFLAGS) $< $(SIMPLE_SRCS) $(LDFLAGS) -o $@

bin/ex07_lab_ui_electrodes$(EXE): example/ex07_lab_ui_electrodes.c $(LAB_SRCS) $(UI_SRCS) libs/lab_ui.h libs/lab_electrode.h libs/e502_ctrl.h
	$(CC) $(CFLAGS) $< $(LAB_SRCS) $(UI_SRCS) $(GUI_LIBS) $(LDFLAGS) -o $@

bin/ex08_ui_template$(EXE): example/ex08_ui_template.c $(CORE_SRCS) $(UI_SRCS) libs/lab_ui.h libs/e502_ctrl.h
	$(CC) $(CFLAGS) $< $(CORE_SRCS) $(UI_SRCS) $(GUI_LIBS) $(LDFLAGS) -o $@

bin/ex%$(EXE): example/ex%.c $(LAB_SRCS) libs/e502_ctrl.h libs/e502_sim.h libs/lab_electrode.h
	$(CC) $(CFLAGS) $< $(LAB_SRCS) $(LDFLAGS) -o $@

test: bin/test_stand$(EXE)
	./bin/test_stand$(EXE)

clean:
	@$(RM_BIN)
