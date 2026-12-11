# My Makefile

# The Compiler
CC := gcc
CFLAGS := -Wall -Wextra -g

.PHONY: all clean

all: program

program: main.o parser.o
	$(CC) $(CFLAGS) -o $@ $^

main.o: main.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@
parser.o: parser.c parser.h
	$(CC) $(CFLAGS) -c $< -o $@
clean:
	$(RM) program *.o