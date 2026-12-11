CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
PYTHON ?= python3

.PHONY: all test clean

all: build/music-player

build/music-player: src/player.c
	mkdir -p build
	$(CC) $(CFLAGS) $< -o $@

test: build/music-player
	$(PYTHON) tests/test_player.py ./build/music-player

clean:
	rm -rf build
