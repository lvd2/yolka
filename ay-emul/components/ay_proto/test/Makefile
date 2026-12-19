# PC unit tests for ay_proto:  make -C components/ay_proto/test
CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -Werror -O2 -g -fsanitize=address,undefined
INC     := -I../include

test_ay_proto: test_ay_proto.c ../ay_proto.c ../include/ay_proto.h
	$(CC) $(CFLAGS) $(INC) -o $@ test_ay_proto.c ../ay_proto.c

.PHONY: run clean
run: test_ay_proto
	./test_ay_proto

clean:
	rm -f test_ay_proto
