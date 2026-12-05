
CC := clang
CFLAGS := -g -Wall -Wno-deprecated-declarations -Werror

all: decoder

clean:
	rm -rf decoder decoder.dSYM

decoder: decoder.c
	$(CC) $(CFLAGS) -o decoder decoder.c -pthread 

format:
	@echo "Reformatting source code."
	@clang-format -i --style=file $(wildcard *.c) $(wildcard *.h)
	@echo "Done."

.PHONY: all clean format