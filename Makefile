# In order to compile in DEBUG mode, pass -DDEBUG or run `make debug`.

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -O2
LDFLAGS ?= -lpthread

.PHONY: default info debug run test bench clean

default: info

info:
	$(CC) $(CFLAGS) example.c zlog.c -o example $(LDFLAGS)

debug:
	$(CC) $(CFLAGS) -DDEBUG example.c zlog.c -o example $(LDFLAGS)

run: info
	./example

test:
	$(CC) $(CFLAGS) -DDEBUG tests/test_zlog.c zlog.c -o test_zlog -I. $(LDFLAGS)
	./test_zlog

bench:
	$(CC) -std=c99 -Wall -Wextra -O3 benchmarks/bench_zlog.c zlog.c -o bench_zlog -I. $(LDFLAGS)
	./bench_zlog

clean:
	rm -f example test_zlog bench_zlog
