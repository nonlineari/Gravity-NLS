# NLS Codec for macOS, plus the portable encoder/decoder test.
# On Darwin this links AudioToolbox, AVFoundation, CoreFoundation, and CoreAudio.
# Elsewhere it builds and runs the byte test. The .component is not linked here.

CC ?= clang
CFLAGS_TEST := -std=c11 -Wall -Wextra -Werror -I.
UNAME_S := $(shell uname -s)

.PHONY: all test component clean

ifeq ($(UNAME_S),Darwin)
all: test component
else
all: test
endif

test: build/nls_bytes_test
	./build/nls_bytes_test

build/nls_bytes_test: nls_bytes.c nls_stream.c nls_bytes_test.c nls_bytes.h nls_stream.h
	mkdir -p build
	$(CC) $(CFLAGS_TEST) -o $@ nls_bytes.c nls_stream.c nls_bytes_test.c -lm

COMPONENT := build/NLSCodec.component
BINARY := $(COMPONENT)/Contents/MacOS/NLSCodec

component: $(BINARY)

$(COMPONENT)/Contents/Info.plist: Info.plist
	mkdir -p $(COMPONENT)/Contents
	cp Info.plist $@

$(BINARY): NLSCodec.c NLSAudioFile.m nls_bytes.c nls_stream.c nls_apple_layout.c \
		nls_bytes.h nls_stream.h nls_apple_layout.h nls_component.h NLSAudioFile.h \
		$(COMPONENT)/Contents/Info.plist
	mkdir -p $(COMPONENT)/Contents/MacOS
	$(CC) -bundle -fobjc-arc -Wall -Wextra -Werror -I. \
		-framework AudioToolbox -framework AVFoundation \
		-framework CoreFoundation -framework CoreAudio \
		-mmacosx-version-min=10.13 \
		-o $@ NLSCodec.c NLSAudioFile.m nls_bytes.c nls_stream.c nls_apple_layout.c

clean:
	rm -rf build
