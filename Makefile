CC     ?= cc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion -Iinclude
LIB    := -lm

.PHONY: all test p10 clean

all: build/noumts_test

build/noumts_test: src/noumts.c tests/noumts_test.c include/noumts.h
	@mkdir -p build
	$(CC) $(CFLAGS) src/noumts.c tests/noumts_test.c -o build/noumts_test $(LIB)

p10:
	@python3 -c 'import sys; lines=open("src/noumts.c").read().splitlines(); st=[k for k,l in enumerate(lines) if l=="{"]; en=[k for k,l in enumerate(lines) if l=="}"]; pairs=[(s, next((e for e in en if e>s), s)) for s in st]; [print(f"P10_LONG_FN line {s+1}: {e-s+1} lines") for s,e in pairs if e-s+1>60]; bad=sum(1 for s,e in pairs if e-s+1>60); print(f"P10_FN_LEN_CHECK bad={bad}"); sys.exit(1 if bad else 0)'

test: build/noumts_test p10
	./build/noumts_test

clean:
	rm -rf build
