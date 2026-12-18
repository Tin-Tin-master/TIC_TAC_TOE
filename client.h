#ifndef CLIENT_H
#define CLIENT_H

#include "net_io.h"

typedef struct {
    NetPeer net;
    char my_symbol;
    char current_turn;
    int n, k;
    int custom_n, custom_k;
    char board[MAX_BOARD_CELLS + 1];
    char status_msg[256];
    bool game_started;
    bool game_over;
    bool move_pending;
    bool rematch_requested;
    int cursor_x, cursor_y;
    int view_row, view_column;
    int visible_rows, visible_columns;
    int cell_width;
} ClientContext;

void client_context_init(ClientContext *ctx, int fd, int n, int k);
bool handle_message(ClientContext *ctx, const char *line);
bool client_request_move(ClientContext *ctx);
bool client_request_rematch(ClientContext *ctx);
void draw_ui(ClientContext *ctx);

#endif
