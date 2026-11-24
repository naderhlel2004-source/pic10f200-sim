CC     = gcc
CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g -Iinclude -Isrc
SRC    = src/p10_core.c

build/test_reset: tests/test_reset.c $(SRC) include/pic10f200.h src/p10_internal.h
	mkdir -p build
	$(CC) $(CFLAGS) tests/test_reset.c $(SRC) -o build/test_reset

test: build/test_reset
	./build/test_reset

clean:
	rm -rf build