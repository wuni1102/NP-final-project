CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g -Iinclude -Ithird_party -Ithird_party/raylib/src

RAYLIB_DIR = third_party/raylib/src
RAYLIB_LIB = $(RAYLIB_DIR)/libraylib.a

# 自動偵測 Linux / macOS / Windows 並配置底層圖形與網路連結參數
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
    LDFLAGS = -lGL -lm -lpthread -ldl -lrt -lX11
endif
ifeq ($(UNAME_S),Darwin)
    LDFLAGS = -framework OpenGL -framework Cocoa -framework IOKit -lpthread
endif
ifeq ($(OS),Windows_NT)
    LDFLAGS = -lopengl32 -lgdi32 -lwinmm -lws2_32 -lpthread
endif

CLIENT_SRCS = src/main.c src/protocol.c src/client_state.c src/client_net.c src/ui_menus.c src/game_render.c
SERVER_SRCS = src/server_main.c src/server_room.c src/server_physics.c src/protocol.c

.PHONY: all client server clean clean-all

all: $(RAYLIB_LIB) client

$(RAYLIB_LIB):
	$(MAKE) -C $(RAYLIB_DIR) PLATFORM=PLATFORM_DESKTOP

client: $(CLIENT_SRCS) $(RAYLIB_LIB)
	$(CC) $(CFLAGS) $(CLIENT_SRCS) $(RAYLIB_LIB) -o $@ $(LDFLAGS)

server: $(SERVER_SRCS)
	$(CC) $(CFLAGS) $(SERVER_SRCS) -o $@ -lpthread -lm

clean:
	rm -f client server client.exe server.exe

clean-all: clean
	$(MAKE) -C $(RAYLIB_DIR) clean