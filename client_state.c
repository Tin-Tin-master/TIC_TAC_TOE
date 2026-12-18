#include "client.h"

#include <stdio.h>
#include <string.h>

void client_context_init(ClientContext *ctx, int fd, int n, int k) {
    memset(ctx, 0, sizeof(*ctx));
    net_init(&ctx->net, fd);
    ctx->my_symbol = '?';
    ctx->current_turn = '-';
    ctx->n = ctx->k = 3;
    ctx->custom_n = n;
    ctx->custom_k = k;
    memset(ctx->board, '.', 9);
    ctx->board[9] = '\0';
    snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Connected. Waiting for server...");
}

bool handle_message(ClientContext *ctx, const char *line) {
    const char *arguments = protocol_arguments(line, MSG_WELCOME);
    if (arguments) {
        if (strlen(arguments) != 1 || (*arguments != 'X' && *arguments != 'O')) return false;
        ctx->my_symbol = *arguments;
        ctx->current_turn = '-';
        ctx->game_started = ctx->game_over = ctx->move_pending = false;
        ctx->rematch_requested = false;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "You are %c. Waiting for opponent...", *arguments);
        /* Նույն handshake-ը կիրառվում է նաև հակառակորդի հեռանալուց հետո։ */
        return *arguments != 'X' || net_queuef(&ctx->net, "%s %d %d", CMD_CONFIG,
                                              ctx->custom_n, ctx->custom_k);
    }
    arguments = protocol_arguments(line, MSG_SETTINGS);
    if (!arguments) arguments = protocol_arguments(line, MSG_CONFIGURED);
    if (arguments) {
        int values[2];
        if (!protocol_parse_ints(arguments, values, 2) || !protocol_valid_rules(values[0], values[1]))
            return false;
        ctx->n = values[0];
        ctx->k = values[1];
        memset(ctx->board, '.', (size_t)ctx->n * (size_t)ctx->n);
        ctx->board[ctx->n * ctx->n] = '\0';
        ctx->cursor_x = ctx->cursor_y = ctx->view_row = ctx->view_column = 0;
        ctx->game_started = ctx->game_over = ctx->move_pending = false;
        ctx->current_turn = '-';
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Rules: %dx%d, K=%d. Waiting...", ctx->n, ctx->n, ctx->k);
        return true;
    }
    if (strcmp(line, MSG_WAIT) == 0) {
        ctx->game_started = false;
        ctx->current_turn = '-';
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Waiting for opponent and configuration...");
        return true;
    }
    if (strcmp(line, MSG_START) == 0) {
        ctx->game_started = true;
        ctx->game_over = ctx->move_pending = ctx->rematch_requested = false;
        ctx->cursor_x = ctx->cursor_y = 0;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Game started!");
        return true;
    }
    arguments = protocol_arguments(line, MSG_STATE);
    if (arguments) {
        size_t cells = (size_t)ctx->n * (size_t)ctx->n;
        if (strlen(arguments) != cells + 2 || arguments[cells] != ' ') return false;
        char turn = arguments[cells + 1];
        if (turn != 'X' && turn != 'O' && turn != '-') return false;
        for (size_t i = 0; i < cells; ++i)
            if (arguments[i] != '.' && arguments[i] != 'X' && arguments[i] != 'O') return false;
        memcpy(ctx->board, arguments, cells);
        ctx->board[cells] = '\0';
        ctx->current_turn = turn;
        ctx->game_over = turn == '-';
        ctx->move_pending = false;
        if (turn == '-') snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Game finished.");
        else snprintf(ctx->status_msg, sizeof(ctx->status_msg), "%s (turn: %c)",
                      turn == ctx->my_symbol ? "Your turn" : "Opponent's turn", turn);
        return true;
    }
    arguments = protocol_arguments(line, MSG_END);
    if (arguments) {
        if (strcmp(arguments, "DRAW") != 0 && strcmp(arguments, "WIN X") != 0 &&
            strcmp(arguments, "WIN O") != 0 && strcmp(arguments, "OPPONENT_LEFT") != 0) return false;
        ctx->game_over = true;
        ctx->current_turn = '-';
        ctx->move_pending = ctx->rematch_requested = false;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Result: %s. Press R for rematch.", arguments);
        return true;
    }
    arguments = protocol_arguments(line, MSG_ERROR);
    if (arguments) {
        if (*arguments == '\0') return false;
        ctx->move_pending = ctx->rematch_requested = false;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Error: %.220s", arguments);
        return true;
    }
    if (strcmp(line, "OK MOVE") == 0) {
        /* OK-ն կարող է STATE-ից առանձին TCP փաթեթով հասնել. դեռ սպասում ենք դաշտին։ */
        return true;
    }
    if (strcmp(line, "REMATCH ASK") == 0) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Opponent wants a rematch. Press R to accept.");
        return true;
    }
    if (strcmp(line, "REMATCH WAIT") == 0) {
        ctx->rematch_requested = true;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Rematch requested. Waiting for opponent...");
        return true;
    }
    return line[0] == '\0';
}

bool client_request_move(ClientContext *ctx) {
    if (!ctx->game_started || ctx->game_over || ctx->move_pending) return true;
    if (ctx->current_turn != ctx->my_symbol) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "It is %c's turn.", ctx->current_turn);
        return true;
    }
    int index = ctx->cursor_y * ctx->n + ctx->cursor_x;
    if (ctx->board[index] != '.') {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "This cell is occupied.");
        return true;
    }
    /* Տեղում X/O չենք նկարում. սպասում ենք server-ի հաստատված STATE-ին։ */
    if (!net_queuef(&ctx->net, "%s %d", CMD_MOVE, index)) return false;
    ctx->move_pending = true;
    return true;
}

bool client_request_rematch(ClientContext *ctx) {
    if (!ctx->game_started || !ctx->game_over || ctx->rematch_requested) return true;
    if (!net_queuef(&ctx->net, "%s", CMD_REMATCH)) return false;
    ctx->rematch_requested = true;
    snprintf(ctx->status_msg, sizeof(ctx->status_msg), "Rematch requested. Waiting for opponent...");
    return true;
}
