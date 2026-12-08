# Jarvis C versiyasi.
#   make          -> build/jarvisd
#   make test     -> C birlik testlari
#   make asan     -> AddressSanitizer + UBSan bilan testlar (xotira xatolarini topish)
#   make clean

CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wpedantic -Wshadow -pthread
LDLIBS  += -lm -lsystemd -pthread

CORE = src/util.c src/config.c src/one_euro.c src/geometry.c src/hand_state.c src/tracking.c \
       src/motion.c src/state_machine.c src/input.c src/input_portal.c src/input_uinput.c \
       src/proc.c src/actions.c src/ipc.c
HDRS = $(wildcard src/*.h)

all: build/jarvisd

build:
	mkdir -p build

build/jarvisd: $(CORE) src/main.c $(HDRS) | build
	$(CC) $(CFLAGS) -o $@ $(CORE) src/main.c $(LDLIBS)

build/test_core: $(CORE) tests/test_core.c $(HDRS) | build
	$(CC) $(CFLAGS) -Isrc -o $@ $(CORE) tests/test_core.c $(LDLIBS)

test: build/test_core
	./build/test_core

asan: | build
	$(CC) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c11 -D_GNU_SOURCE -Wall -Wextra \
	    -pthread -Isrc -o build/test_core_asan $(CORE) tests/test_core.c $(LDLIBS)
	./build/test_core_asan
	$(CC) -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c11 -D_GNU_SOURCE -Wall -Wextra \
	    -pthread -o build/jarvisd_asan $(CORE) src/main.c $(LDLIBS)

clean:
	rm -rf build

.PHONY: all test asan clean
