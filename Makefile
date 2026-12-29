LLVM_PREFIX ?= $(shell llvm-config-19 --prefix)
CFLAGS ?= -O2 -g
SOURCES := $(wildcard src/*.c)

cguard: $(SOURCES) src/check.h Makefile
	$(CC) $(CPPFLAGS) -I$(LLVM_PREFIX)/include $(CFLAGS) -std=c23 -Wall -Wextra -Wpedantic -Werror $(SOURCES) $(LDFLAGS) -L$(LLVM_PREFIX)/lib -lclang -o $@

.PHONY: test clean sanitize
test: cguard
	sh tests/check.sh ./cguard

sanitize:
	$(MAKE) -B cguard CC=clang CFLAGS="-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer"
	sh tests/check.sh ./cguard

clean:
	$(RM) cguard
