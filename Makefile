# Makefile D4C Engine

CC := gcc
CFLAGS := -Wall -Wextra -g -O2

.PHONY: all clean

all: program d4c_track benchmarks/r_benchmark tests/dummy_target

program: main.o parser.o memread.o
	$(CC) $(CFLAGS) -o $@ $^

d4c_track: d4c_track.o parser.o memread.o softdirty.o
	$(CC) $(CFLAGS) -o $@ $^

main.o: main.c parser.h memread.h
	$(CC) $(CFLAGS) -c $< -o $@
d4c_track.o: d4c_track.c parser.h memread.h softdirty.h
	$(CC) $(CFLAGS) -c $< -o $@
parser.o: parser.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@
memread.o: memread.c memread.h
	$(CC) $(CFLAGS) -c $< -o $@
softdirty.o: softdirty.c softdirty.h parser.h memread.h
	$(CC) $(CFLAGS) -c $< -o $@

benchmarks/r_benchmark: benchmarks/r_benchmark.c
	$(CC) $(CFLAGS) -o $@ $<
tests/dummy_target: tests/dummy_target.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	$(RM) program d4c_track benchmarks/r_benchmark tests/dummy_target *.o
