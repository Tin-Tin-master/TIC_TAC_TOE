#include "game_logic.h"
#include "protocol.h"

#include <stdlib.h>
#include <string.h>

GameState *create_game(int n, int k) {
    if (!protocol_valid_rules(n, k)) return NULL;
    GameState *game = calloc(1, sizeof(*game));
    if (!game) return NULL;
    game->n = n;
    game->k = k;
    game->board = malloc((size_t)n * (size_t)n + 1);
    if (!game->board) { free(game); return NULL; }
    reset_game(game);
    return game;
}

void free_game(GameState *game) {
    if (game) { free(game->board); free(game); }
}

void reset_game(GameState *game) {
    if (!game) return;
    size_t size = (size_t)game->n * (size_t)game->n;
    memset(game->board, '.', size);
    game->board[size] = '\0';
    game->current_turn = 'X';
    game->game_over = false;
    game->winner = '-';
    /* configured-ը պահպանվում է, որպեսզի rematch-ը պահի նույն կանոնները։ */
}

GameRoom *create_room(int room_id) {
    GameRoom *room = calloc(1, sizeof(*room));
    if (!room) return NULL;
    room->room_id = room_id;
    room->fd_x = room->fd_o = -1;
    room->game = create_game(3, 3);
    if (!room->game) { free(room); return NULL; }
    return room;
}

void free_room(GameRoom *room) {
    if (room) { free_game(room->game); free(room); }
}

void reset_room(GameRoom *room) {
    if (!room) return;
    room->fd_x = room->fd_o = -1;
    room->rematch_x = room->rematch_o = false;
    room->active = false;
    reset_game(room->game);
    room->game->configured = false;
}

bool is_board_full(const GameState *game) {
    if (!game || !game->board) return false;
    return memchr(game->board, '.', (size_t)game->n * (size_t)game->n) == NULL;
}

bool check_winner(GameState *game, int last_index) {
    if (!game || !game->board || last_index < 0 ||
        last_index >= game->n * game->n) return false;
    char player = game->board[last_index];
    if (player != 'X' && player != 'O') return false;
    const int directions[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};
    int row = last_index / game->n;
    int column = last_index % game->n;
    /* Ամեն ուղղությամբ հաշվում ենք վերջին քայլի երկու կողմերի անընդմեջ նշանները։ */
    for (int d = 0; d < 4; ++d) {
        int count = 1;
        for (int sign = -1; sign <= 1; sign += 2) {
            for (int step = 1; step < game->k; ++step) {
                int r = row + sign * step * directions[d][0];
                int c = column + sign * step * directions[d][1];
                if (r < 0 || r >= game->n || c < 0 || c >= game->n ||
                    game->board[r * game->n + c] != player) break;
                ++count;
            }
        }
        if (count >= game->k) {
            game->winner = player;
            game->game_over = true;
            return true;
        }
    }
    return false;
}

bool make_move(GameState *game, int index, char player) {
    if (!game || !game->configured || game->game_over ||
        (player != 'X' && player != 'O') || player != game->current_turn ||
        index < 0 || index >= game->n * game->n || game->board[index] != '.')
        return false;
    game->board[index] = player;
    if (check_winner(game, index)) return true;
    if (is_board_full(game)) {
        game->game_over = true;
        game->winner = '-';
    } else {
        game->current_turn = player == 'X' ? 'O' : 'X';
    }
    return true;
}
