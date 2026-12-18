CC ?= gcc
CFLAGS := -std=c11 -Wall -Wextra -Werror -O2

TARGET := lab_mem
SRCS := main.c allocator_buddy.c adt_array.c

all: $(TARGET)

$(TARGET): $(SRCS) allocator.h adt_array.h
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET)

clean:
	rm -f $(TARGET)
