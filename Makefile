# In order to compile in DEBUG mode, pass -DDEBUG or run `make debug`.

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -O2
LDFLAGS ?= -lpthread

.PHONY: default info debug run test clean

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

clean:
	rm -f example test_zlog
