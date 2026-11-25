CC     = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g -Iinclude -Isrc
SRC    = src/p10_core.c src/p10_exec.c
HDR    = include/pic10f200.h src/p10_internal.h
TESTS  = build/test_reset build/test_step

build/%: tests/%.c $(SRC) $(HDR)
	mkdir -p build
	$(CC) $(CFLAGS) $< $(SRC) -o $@

test: $(TESTS)
	./build/test_reset
	./build/test_step

clean:
	rm -rf build
