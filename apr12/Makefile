# APR12 player test. The GIF is the picture. The sibling .nls is the clock.

CC ?= cc
CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -I. -I../avfoundation

.PHONY: all test clean

all: test

test: build/apr12_test
	./build/apr12_test

build/apr12_test: apr12.c apr12_test.c apr12.h ../avfoundation/nls_bytes.c ../avfoundation/nls_bytes.h
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ apr12.c apr12_test.c ../avfoundation/nls_bytes.c -lm

clean:
	rm -rf build
