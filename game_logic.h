#ifndef GAME_LOGIC_H
#define GAME_LOGIC_H

#include <stdbool.h>

typedef struct {
    int n;
    int k;
    char *board; /* n*n նշան և վերջավորող '\0'. դատարկ վանդակը '.' է։ */
    char current_turn;
    bool game_over;
    char winner; /* 'X', 'O', կամ '-'՝ հաղթող դեռ չկա / ոչ-ոքի։ */
    bool configured;
} GameState;

typedef struct {
    int room_id;
    int fd_x;
    int fd_o;
    bool rematch_x;
    bool rematch_o;
    GameState *game;
    bool active; /* true՝ երկու խաղացողն էլ կան, և խաղը մեկնարկել է։ */
} GameRoom;

GameState *create_game(int n, int k);
void free_game(GameState *game);
void reset_game(GameState *game);
GameRoom *create_room(int room_id);
void free_room(GameRoom *room);
void reset_room(GameRoom *room);
bool make_move(GameState *game, int index, char player);
bool check_winner(GameState *game, int last_index);
bool is_board_full(const GameState *game);

#endif
