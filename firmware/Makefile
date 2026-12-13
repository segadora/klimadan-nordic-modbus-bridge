# Host build of the hardware-independent core and its tests (the ESP-IDF build is
# `idf.py build`, see README.md). `make test` is what CI runs.
CC      ?= cc
CFLAGS  ?= -std=c11 -O1 -g -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion \
           -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
CORE    := core/kl_frame.c core/kl_model.c core/kl_bus.c core/kl_json.c core/kl_logring.c core/kl_jparse.c
TESTS   := test/test_main.c test/sim.c

.PHONY: test clean
test: build/test_core
	./build/test_core

build/test_core: $(CORE) $(TESTS) $(wildcard core/*.h test/*.h) | build
	$(CC) $(CFLAGS) -Icore -Itest $(CORE) $(TESTS) -o $@

build:
	mkdir -p build

clean:
	rm -rf build
