# 工业物联网设备接入网关 - Makefile
CC       = gcc
CFLAGS   = -Wall -Wextra -g -O2 -std=c11
LDFLAGS  = -lpthread
INC      = -I./include

SRC_DIR  = src
OBJ_DIR  = build
BIN      = gateway

SRCS     = $(wildcard $(SRC_DIR)/*.c)
OBJS     = $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SRCS))

.PHONY: all clean run debug

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
	@echo "[OK] Build finished: $(BIN)"

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) $(INC) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

clean:
	rm -rf $(OBJ_DIR) $(BIN)

run: all
	./$(BIN) -p 8899

debug: all
	gdb --args ./$(BIN) -p 8899 -v
