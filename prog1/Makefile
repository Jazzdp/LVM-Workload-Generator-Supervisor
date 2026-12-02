CC ?= gcc
CFLAGS ?= -O2
CPPFLAGS ?= -Iinclude
LDFLAGS ?=
LDLIBS ?= -pthread -lm

SOURCES = src/main.c src/config.c src/simulator.c src/poisson.c src/file_manager.c
OBJECTS = $(SOURCES:.c=.o)

.PHONY: all clean run

all: simulator

simulator: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) -std=c11 -Wall -Wextra -Wpedantic $(CFLAGS) $(CPPFLAGS) -c -o $@ $<

run: simulator
	./simulator

clean:
	rm -f $(OBJECTS) simulator
