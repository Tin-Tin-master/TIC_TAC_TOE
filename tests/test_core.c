#define _POSIX_C_SOURCE 200809L
#include "client.h"
#include "game_logic.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static bool visited[19683]; /* 3^9 հնարավոր կոդավորում։ */
static int states;

static char oracle_winner(const char *board) {
    const int lines[8][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},
                            {1,4,7},{2,5,8},{0,4,8},{2,4,6}};
    for (int i = 0; i < 8; ++i) {
        char player = board[lines[i][0]];
        if (player != '.' && player == board[lines[i][1]] && player == board[lines[i][2]])
            return player;
    }
    return '-';
}

static void explore(GameState *game) {
    int code = 0;
    for (int i = 0; i < 9; ++i)
        code = code * 3 + (game->board[i] == '.' ? 0 : game->board[i] == 'X' ? 1 : 2);
    if (visited[code]) return;
    visited[code] = true;
    ++states;
    if (game->game_over) {
        for (int i = 0; i < 9; ++i) assert(!make_move(game, i, game->current_turn));
        return;
    }
    assert(!make_move(game, -1, game->current_turn));
    assert(!make_move(game, 9, game->current_turn));
    for (int i = 0; i < 9; ++i) {
        GameState saved = *game;
        char board[10];
        memcpy(board, game->board, sizeof(board));
        if (game->board[i] != '.') {
            assert(!make_move(game, i, game->current_turn));
            continue;
        }
        char player = game->current_turn;
        assert(!make_move(game, i, player == 'X' ? 'O' : 'X'));
        assert(make_move(game, i, player));
        assert(game->board[i] == player);
        char expected = oracle_winner(game->board);
        bool full = memchr(game->board, '.', 9) == NULL;
        assert(game->winner == expected);
        assert(game->game_over == (expected != '-' || full));
        if (!game->game_over) assert(game->current_turn != player);
        explore(game);
        *game = saved;
        memcpy(game->board, board, sizeof(board));
    }
}

static void test_rules(void) {
    assert(!create_game(2, 2));
    assert(!create_game(33, 3));
    assert(!create_game(3, 4));
    GameState *game = create_game(3, 3);
    assert(game);
    assert(!make_move(game, 0, 'X')); /* Նախ պետք է հաստատել CONFIG-ը։ */
    game->configured = true;
    explore(game);
    assert(states == 5478);
    assert(!check_winner(game, -1));
    assert(!check_winner(game, 9));
    free_game(game);

    const int directions[4][2] = {{0,1},{1,0},{1,1},{1,-1}};
    for (int n = 4; n <= MAX_BOARD_SIZE; ++n) {
        for (int k = 3; k <= n; ++k) {
            game = create_game(n, k);
            assert(game);
            game->configured = true;
            for (int d = 0; d < 4; ++d) {
                reset_game(game);
                int row = 0, column = directions[d][1] < 0 ? n - 1 : 0;
                int middle = 0;
                for (int s = 0; s < k; ++s) {
                    int index = (row + s * directions[d][0]) * n + column + s * directions[d][1];
                    game->board[index] = 'O';
                    if (s == k / 2) middle = index;
                }
                assert(check_winner(game, middle));
                assert(game->winner == 'O' && game->game_over);
            }
            free_game(game);
        }
    }
}

static void test_protocol(void) {
    int numbers[2];
    assert(protocol_arguments("MOVE 4", CMD_MOVE));
    assert(!protocol_arguments("MOVEMENT 4", CMD_MOVE));
    assert(protocol_parse_ints(" 4\t3 ", numbers, 2) && numbers[0] == 4 && numbers[1] == 3);
    assert(!protocol_parse_ints("4", numbers, 2));
    assert(!protocol_parse_ints("4 3 2", numbers, 2));
    assert(!protocol_parse_ints("4x 3", numbers, 2));
    assert(!protocol_parse_ints("\v4 3", numbers, 2));
    assert(!protocol_parse_ints("+ 3", numbers, 2));
    assert(!protocol_parse_ints("9999999999999999999999 3", numbers, 2));
    assert(protocol_valid_rules(32, 32));
    assert(!protocol_valid_rules(33, 3));
}

static void test_network(void) {
    int sockets[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    assert(net_set_nonblocking(sockets[0]) && net_set_nonblocking(sockets[1]));
    NetPeer *peer = malloc(sizeof(*peer));
    assert(peer);
    net_init(peer, sockets[0]);
    assert(send(sockets[1], "MO", 2, 0) == 2);
    assert(net_receive(peer) == 2);
    char line[MAX_PROTOCOL_LINE + 1];
    assert(net_next_line(peer, line, sizeof(line)) == 0);
    const char rest[] = "VE 4\r\nMOVE 5\nCONFIG 3";
    assert(send(sockets[1], rest, sizeof(rest) - 1, 0) == (ssize_t)sizeof(rest) - 1);
    assert(net_receive(peer) > 0);
    assert(net_next_line(peer, line, sizeof(line)) == 1 && strcmp(line, "MOVE 4") == 0);
    assert(net_next_line(peer, line, sizeof(line)) == 1 && strcmp(line, "MOVE 5") == 0);
    assert(net_next_line(peer, line, sizeof(line)) == 0);
    assert(send(sockets[1], " 3\n", 3, 0) == 3);
    assert(net_receive(peer) > 0);
    assert(net_next_line(peer, line, sizeof(line)) == 1 && strcmp(line, "CONFIG 3 3") == 0);

    /* Փոքր socket buffer-ը ստիպում է send()-ին մասնակի ուղարկել և վերադարձնել EAGAIN։ */
    int size = 1024;
    assert(setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size)) == 0);
    char payload[1001];
    memset(payload, 'z', 1000); payload[1000] = '\0';
    for (int i = 0; i < 60; ++i) assert(net_queuef(peer, "%s", payload));
    assert(net_flush(peer));
    assert(net_has_output(peer));
    size_t received = 0;
    for (int attempt = 0; attempt < 10000 && (net_has_output(peer) || received < 60060); ++attempt) {
        assert(net_flush(peer));
        char buffer[4096];
        ssize_t count = recv(sockets[1], buffer, sizeof(buffer), 0);
        if (count < 0) { assert(errno == EAGAIN || errno == EWOULDBLOCK); continue; }
        for (ssize_t i = 0; i < count; ++i) {
            assert(buffer[i] == (received % 1001 == 1000 ? '\n' : 'z'));
            ++received;
        }
    }
    assert(received == 60060 && !net_has_output(peer));
    assert(!net_queuef(peer, "bad\nframe"));
    net_init(peer, sockets[0]);
    assert(!net_queuef(peer, "%c", 0));
    net_init(peer, sockets[0]);
    memcpy(peer->input, "MOVE\0 1\n", 8); peer->input_length = 8;
    assert(net_next_line(peer, line, sizeof(line)) == -1);
    net_init(peer, sockets[0]);
    memset(peer->input, 'x', MAX_PROTOCOL_LINE + 2);
    peer->input_length = MAX_PROTOCOL_LINE + 2;
    assert(net_next_line(peer, line, sizeof(line)) == -1);
    free(peer);
    close(sockets[0]); close(sockets[1]);
}

static void test_client_state(void) {
    ClientContext *ctx = malloc(sizeof(*ctx));
    assert(ctx);
    client_context_init(ctx, 1, 3, 3);
    assert(handle_message(ctx, "WELCOME X"));
    assert(memcmp(ctx->net.output, "CONFIG 3 3\n", 11) == 0);
    assert(handle_message(ctx, "SETTINGS 3 3"));
    assert(!ctx->game_started);
    assert(client_request_move(ctx) && !ctx->move_pending);
    assert(handle_message(ctx, "START"));
    assert(handle_message(ctx, "STATE ......... X"));
    ctx->cursor_y = ctx->cursor_x = 1;
    assert(client_request_move(ctx));
    assert(ctx->move_pending && ctx->board[4] == '.');
    size_t queued = ctx->net.output_end;
    assert(client_request_move(ctx) && ctx->net.output_end == queued);
    assert(handle_message(ctx, "OK MOVE") && ctx->move_pending);
    assert(handle_message(ctx, "STATE ....X.... O") && !ctx->move_pending);
    assert(ctx->board[4] == 'X');
    assert(handle_message(ctx, "ERROR NOT YOUR TURN"));
    assert(strstr(ctx->status_msg, "Error: NOT YOUR TURN"));
    assert(!handle_message(ctx, "STATE .... X"));
    assert(!handle_message(ctx, "SETTINGS 33 3"));
    assert(handle_message(ctx, "STATE XXXOO.... -"));
    assert(handle_message(ctx, "END WIN X") && ctx->game_over);
    assert(strstr(ctx->status_msg, "WIN X"));
    assert(client_request_rematch(ctx) && ctx->rematch_requested);
    assert(handle_message(ctx, "START") && !ctx->game_over && !ctx->rematch_requested);
    assert(handle_message(ctx, "STATE ......... X"));
    assert(handle_message(ctx, "END OPPONENT_LEFT"));
    assert(handle_message(ctx, "WELCOME X") && !ctx->game_started);
    assert(handle_message(ctx, "SETTINGS 3 3") && !ctx->game_over);
    assert(handle_message(ctx, "WAIT"));
    free(ctx);
}

int main(void) {
    test_protocol();
    test_rules();
    test_network();
    test_client_state();
    printf("Core checks passed: %d reachable 3x3 states, N/K rules, TCP buffering, client state.\n", states);
    return 0;
}
