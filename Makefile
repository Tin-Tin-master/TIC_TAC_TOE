CC ?= cc
PYTHON ?= python3
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
CPPFLAGS += -I.
CURSES_CFLAGS ?= $(shell pkg-config --cflags ncurses 2>/dev/null)
CURSES_LIBS ?= $(shell pkg-config --libs ncurses 2>/dev/null || echo -lncurses)
BUILD_DIR := .build
COMMON := $(BUILD_DIR)/protocol.o $(BUILD_DIR)/net_io.o
GAME := $(BUILD_DIR)/game_logic.o
CLIENT_STATE := $(BUILD_DIR)/client_state.o
OBJECTS := $(COMMON) $(GAME) $(CLIENT_STATE) $(BUILD_DIR)/server.o $(BUILD_DIR)/client.o $(BUILD_DIR)/tests/test_core.o

.PHONY: all clean test test-core test-server test-client
all: server client

server: $(BUILD_DIR)/server.o $(GAME) $(COMMON)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

client: $(BUILD_DIR)/client.o $(CLIENT_STATE) $(COMMON)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(CURSES_LIBS) -o $@

test-core: $(BUILD_DIR)/tests/test_core.o $(CLIENT_STATE) $(GAME) $(COMMON)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD_DIR)/client.o: CPPFLAGS += $(CURSES_CFLAGS)
$(BUILD_DIR)/tests/test_core.o: CPPFLAGS += -UNDEBUG

# -MMD/-MP-ը ստեղծում է header կախվածությունները. protocol.h-ի փոփոխությունն էլ է վերահավաքվում։
$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

test: all test-core
	./test-core
	$(PYTHON) tests/test_server.py --server ./server
	$(PYTHON) tests/test_client_pty.py --client ./client

test-server: server
	$(PYTHON) tests/test_server.py --server ./server

test-client: client
	$(PYTHON) tests/test_client_pty.py --client ./client

clean:
	rm -rf $(BUILD_DIR) server client test-core

-include $(OBJECTS:.o=.d)
