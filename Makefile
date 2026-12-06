CC      := gcc
CFLAGS  := -Wall -Wextra -Werror -std=c11 -O2
LDFLAGS := -pthread

BIN_DIR := bin
SRC_DIR := src

TARGETS := $(BIN_DIR)/tcp_server $(BIN_DIR)/tcp_client $(BIN_DIR)/udp_server $(BIN_DIR)/udp_client

.PHONY: all clean

all: $(TARGETS)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/tcp_server: $(SRC_DIR)/tcp_server.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

$(BIN_DIR)/tcp_client: $(SRC_DIR)/tcp_client.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@

$(BIN_DIR)/udp_server: $(SRC_DIR)/udp_server.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@

$(BIN_DIR)/udp_client: $(SRC_DIR)/udp_client.c | $(BIN_DIR)
	$(CC) $(CFLAGS) $< -o $@

clean:
	rm -rf $(BIN_DIR)
