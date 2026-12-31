# Build:  make        Run:  make run        Clean:  make clean
CC      ?= gcc
CFLAGS  ?= -std=gnu11 -Wall -Wextra -O2 -g
GEN     := build/gen
CFLAGS  += -Ivendor/raylib/include -Ivendor/monocypher -I$(GEN)
# Replays must come out the same on every computer: no fused multiply-add.
CFLAGS  += -ffp-contract=off
LDLIBS  := vendor/raylib/lib/libraylib.a -lm -lpthread -ldl -lrt

TOOLS := src/server.c src/verify.c src/portraits.c
SRC := $(filter-out $(TOOLS),$(wildcard src/*.c))
OBJ := $(SRC:src/%.c=build/%.o) build/monocypher.o

game: $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDLIBS)

# Dedicated server: no window or sound, for a computer nobody plays on (see README).
SERVER_OBJ := $(filter-out build/main.o build/fx.o build/sfx.o build/space.o build/ghost.o build/spark.o build/glow.o build/ground.o build/keymap.o build/menu.o,$(OBJ)) build/server.o
dewfog-server: $(SERVER_OBJ)
	$(CC) $(SERVER_OBJ) -o $@ $(LDLIBS)
server: dewfog-server

# Replay checker, for dewfog.com: dewfog-verify FILE...
VERIFY_OBJ := $(filter-out build/main.o build/fx.o build/sfx.o build/space.o build/ghost.o build/spark.o build/glow.o build/ground.o build/keymap.o build/menu.o build/net.o build/seal.o build/monocypher.o,$(OBJ)) build/verify.o
# A copy of every checker ever built is kept in checkers/, named by its rules, so
# exports made before a rules change can still be checked (web/serve.py picks the right one).
dewfog-verify: $(VERIFY_OBJ)
	$(CC) $(VERIFY_OBJ) -o $@ $(LDLIBS)
	mkdir -p checkers
	cp $@ checkers/dewfog-verify-$$(sed -n 's/.*0x\([0-9a-f]*\)u.*/\1/p' $(GEN)/rules.h)
verify: dewfog-verify

# Pictures of every particle and player, see-through background, for dewfog.com: build/art/*.png
build/portraits: $(filter-out build/main.o,$(OBJ)) build/portraits.o
	$(CC) $^ -o $@ $(LDLIBS)
art: build/portraits
	mkdir -p build/art
	./build/portraits build/art

# Local stats page: checks a folder of exports and shows what they add up to (see README).
stats: dewfog-verify
	python3 web/serve.py

# The rules' fingerprint. It is remade whenever a rules source file changes, so a
# replay is only ever checked by a build with exactly the same rules.
RULES_SRC := $(addprefix src/,sim.c sim.h entity.c entity.h world.c world.h chemistry.c chemistry.h \
               characters.c characters.h particles.c particles.h dmath.c dmath.h replay.c replay.h \
               slime.c slime.h build.c build.h supply.c supply.h)
$(GEN)/rules.h: $(RULES_SRC)
	mkdir -p $(GEN)
	printf '#define DEWFOG_RULES 0x%su\n' $$(cat $(RULES_SRC) | sha256sum | cut -c1-8) > $@

build/replay.o build/net.o build/main.o build/server.o build/verify.o: $(GEN)/rules.h

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CFLAGS) -c $< -o $@

# The encryption for online play (see src/seal.c).
build/monocypher.o: vendor/monocypher/monocypher.c vendor/monocypher/monocypher.h | build
	$(CC) $(CFLAGS) -c $< -o $@

build:
	mkdir -p build

# Character sprites are generated from set2.py (needs python3 + Pillow).
# The script also writes preview PNGs, which land in build/gen.
$(GEN)/sprites2.h: set2.py
	mkdir -p $(GEN)
	cd $(GEN) && python3 ../../set2.py

build/characters.o: $(GEN)/sprites2.h

$(GEN)/sprites_particles.h: particles.py
	mkdir -p $(GEN)
	cd $(GEN) && python3 ../../particles.py

build/particles.o: $(GEN)/sprites_particles.h

run: game
	./game

clean:
	rm -rf build game dewfog-server dewfog-verify

.PHONY: run clean server verify stats art
