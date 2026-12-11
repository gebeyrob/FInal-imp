
CC := clang
CFLAGS := -g -Wall -Wno-deprecated-declarations -Werror

all: multi-decoder

clean:
	rm -rf multi-decoder multi-decoder.dSYM

decoder: decoder.c
	$(CC) $(CFLAGS) -o multi-decoder multi-decoder.c -pthread 

format:
	@echo "Reformatting source code."
	@clang-format -i --style=file $(wildcard *.c) $(wildcard *.h)
	@echo "Done."

.PHONY: all clean format