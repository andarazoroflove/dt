CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=c11
LDFLAGS ?= -lX11 -lXpm -lm

all: dtwine-frame dtwine-scale

dtwine-frame: dtwine_frame.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

dtwine-scale: dtwine_scale.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f dtwine-frame dtwine-scale

.PHONY: all clean
