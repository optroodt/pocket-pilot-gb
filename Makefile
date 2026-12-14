# Pocket Pilot - Game Boy (DMG) flight game
# Requires GBDK-2020 (tested with 4.4.0). Set GBDK_HOME to your install (trailing slash), e.g.
#   make GBDK_HOME=/opt/gbdk/

ifndef GBDK_HOME
	GBDK_HOME = /opt/gbdk/
endif

LCC      = $(GBDK_HOME)bin/lcc
# MBC1 cartridge, ROM size picked automatically, auto-banking of the plane graphics
LCCFLAGS = -Wl-yt0x01 -Wm-yoA -Wm-yn"POCKETPILOT" -autobank -Wb-ext=.rel
CFLAGS   = -Wf--max-allocs-per-node50000 -Wf--opt-code-size

SRC  = $(wildcard src/*.c)
OBJS = $(patsubst src/%.c,obj/%.o,$(SRC))
ROM  = build/pocketpilot.gb

all: $(ROM)

obj/%.o: src/%.c src/gfx.h
	@mkdir -p obj
	$(LCC) $(LCCFLAGS) $(CFLAGS) -c -o $@ $<

$(ROM): $(OBJS)
	@mkdir -p build
	$(LCC) $(LCCFLAGS) -Wl-j -Wm-yS -o $@ $(OBJS)

# regenerate graphics sources (needs python3 + numpy + pillow)
gfx:
	python3 tools/gen.py

clean:
	rm -rf obj build

.PHONY: all gfx clean
