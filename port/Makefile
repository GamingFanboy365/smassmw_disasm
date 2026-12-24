# Native port, game code and console runtime as a shared library (docs/ports.md).
# Run from the repository root through `make port` / `make port-check`.
REGION ?= usa
CC     ?= gcc
CFLAGS ?= -O1
GEN    := ../build/port/$(REGION)
OBJ    := $(GEN)/obj
SRC    := $(wildcard $(GEN)/*.c)
CORE   := $(wildcard core/*.c)
GAME   := $(wildcard game/*.c)
OBJS   := $(patsubst $(GEN)/%.c,$(OBJ)/%.o,$(SRC)) $(patsubst core/%.c,$(OBJ)/core_%.o,$(CORE)) \
          $(patsubst game/%.c,$(OBJ)/game_%.o,$(GAME))

$(GEN)/libsmas.so: $(OBJS)
	$(CC) -shared -o $@ $^

$(OBJ)/%.o: $(GEN)/%.c core/cpu.h core/gen.h | $(OBJ)
	$(CC) $(CFLAGS) -std=gnu11 -fPIC -w -Icore -c -o $@ $<

$(OBJ)/core_%.o: core/%.c core/cpu.h core/gen.h core/snes.h core/shake.h | $(OBJ)
	$(CC) -O2 -std=gnu11 -fPIC -Wall -Wextra -Icore -c -o $@ $<

$(OBJ)/game_%.o: game/%.c $(wildcard game/*.h) core/cpu.h core/gen.h $(GEN)/labels.h | $(OBJ)
	$(CC) -O2 -std=gnu11 -fPIC -Wall -Wextra -Icore -I$(GEN) -c -o $@ $<

$(OBJ):
	mkdir -p $@

# The playable program; needs SDL 2.
app: ../build/port/smas-$(REGION)

../build/port/smas-$(REGION): $(OBJS) $(OBJ)/desktop_main.o
	$(CC) -o $@ $^ $$(sdl2-config --libs)

$(OBJ)/desktop_main.o: desktop/main.c core/cpu.h core/snes.h | $(OBJ)
	$(CC) -O2 -std=gnu11 -Wall -Wextra -Icore $$(sdl2-config --cflags) $(if $(filter eur,$(REGION)),-DREGION_EUR) -c -o $@ $<
