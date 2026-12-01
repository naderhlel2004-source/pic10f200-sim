# Makefile - simulateur PIC10F200 (bibliotheque C11 + outils + tests)
CC      ?= gcc
STD     := -std=c11
WARN    := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes
CFLAGS  ?= -O2 -g
INC     := -Iinclude -Isrc
LIBSRC  := src/p10_core.c src/p10_mem.c src/p10_periph.c src/p10_exec.c \
           src/p10_hex.c src/p10_dis.c src/p10_json.c
HDR     := include/pic10f200.h src/p10_internal.h
TESTS   := test_reset test_instr test_mem test_hex test_io test_timer \
           test_wdt_sleep test_events test_api test_programs
UNAME_S := $(shell uname -s 2>/dev/null)
ifeq ($(OS),Windows_NT)
  SOEXT := dll
else ifeq ($(UNAME_S),Darwin)
  SOEXT := dylib
else
  SOEXT := so
endif

.PHONY: all lib cli test asan valgrind lint examples pytest check clean

all: lib cli

lib: build/libpic10sim.$(SOEXT) build/libpic10sim.a

build/libpic10sim.$(SOEXT): $(LIBSRC) $(HDR)
	mkdir -p build
	$(CC) $(STD) $(WARN) -Werror $(CFLAGS) -fPIC -fvisibility=hidden -DP10_BUILD_SHARED -shared $(INC) $(LIBSRC) -o $@

build/libpic10sim.a: $(LIBSRC) $(HDR)
	mkdir -p build/obj
	for f in $(LIBSRC); do $(CC) $(STD) $(WARN) -Werror $(CFLAGS) $(INC) -c $$f -o build/obj/$$(basename $$f .c).o || exit 1; done
	ar rcs $@ build/obj/*.o

cli: build/p10sim

build/p10sim: tools/p10sim.c build/libpic10sim.a
	$(CC) $(STD) $(WARN) -Werror $(CFLAGS) $(INC) tools/p10sim.c build/libpic10sim.a -o $@

# Tests unitaires : construits avec le meme code que la bibliotheque (acces aux internes)
build/%: tests/%.c tests/test_util.h $(LIBSRC) $(HDR)
	mkdir -p build
	$(CC) $(STD) $(WARN) -Werror $(CFLAGS) $(INC) $< $(LIBSRC) -o $@

test: $(addprefix build/,$(TESTS))
	@for t in $(TESTS); do ./build/$$t examples/hex || exit 1; done
	@echo "== Tous les tests unitaires C sont passes =="

# Verificateurs dynamiques : ASan + UBSan (comportements indefinis, memoire)
asan:
	mkdir -p build/asan
	@for t in $(TESTS); do \
	  $(CC) $(STD) $(WARN) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $(INC) tests/$$t.c $(LIBSRC) -o build/asan/$$t || exit 1; \
	  ./build/asan/$$t examples/hex || exit 1; \
	done
	@echo "== ASan/UBSan : aucune erreur =="

valgrind: $(addprefix build/,$(TESTS))
	@for t in $(TESTS); do valgrind -q --error-exitcode=9 --leak-check=full ./build/$$t examples/hex || exit 1; done
	@echo "== valgrind : aucune fuite, aucune erreur =="

lint:
	cppcheck --enable=warning,style,performance,portability --error-exitcode=1 --inline-suppr \
	  --suppress=missingIncludeSystem -q $(INC) src tools

# Reassemble les programmes de reference (necessite gputils)
examples:
	for f in examples/asm/*.asm; do b=$$(basename $$f .asm); gpasm -o examples/hex/$$b.hex $$f && rm -f examples/hex/$$b.cod examples/hex/$$b.lst; done

pytest: lib
	cd scripts && python3 -m unittest discover -s tests -v

check: all test asan valgrind lint pytest

clean:
	rm -rf build scripts/__pycache__ scripts/tests/__pycache__
