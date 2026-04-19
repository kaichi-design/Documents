CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -pedantic -O2

.PHONY: all run clean

all: breakout

breakout: breakout.c
	$(CC) $(CFLAGS) -o breakout breakout.c

run: breakout
	./breakout

clean:
	rm -f breakout
