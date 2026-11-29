CC ?= gcc
CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L -DGITAM_WEB_DIR='"$(CURDIR)/web"' -Wall -Wextra -Werror -O2 -Iinclude
LDFLAGS := -lsqlite3 -lzstd -lpthread -lm

SRCS := src/main.c src/json_buf.c src/cdr_decoder.c src/bag_reader.c src/folder_reader.c src/dataset_index.c src/http_server.c
TARGET := gitam-campus-api

all: $(TARGET)

$(TARGET): $(SRCS) include/*.h
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

clean:
	rm -rf $(TARGET) build

.PHONY: all clean
