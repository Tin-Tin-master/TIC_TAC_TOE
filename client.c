#define _POSIX_C_SOURCE 200809L
#include "client.h"

#include <errno.h>
#include <locale.h>
#include <ncurses.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BOARD_Y 8
#define BOARD_X 2

static volatile sig_atomic_t stopping;
static bool colors_enabled;

static void stop_client(int signal_number) {
    (void)signal_number;
    stopping = 1;
}

static void present_screen(void) {
    /* Ցանցային թարմացումը հասցնում ենք terminal-ին նույն event loop-ի ընթացքում։ */
    (void)wnoutrefresh(stdscr);
    (void)doupdate();
}

void draw_ui(ClientContext *ctx) {
    int height, width;
    getmaxyx(stdscr, height, width);
    erase();
    ctx->visible_rows = ctx->visible_columns = 0;
    if (height < 15 || width < 36) {
        mvaddnstr(0, 0, "Enlarge terminal to at least 36x15.", width > 0 ? width - 1 : 0);
        if (height > 1) mvaddnstr(1, 0, "Q: quit", width > 0 ? width - 1 : 0);
        present_screen();
        return;
    }
    attron(A_BOLD);
    mvaddnstr(1, 2, "NETWORK TIC-TAC-TOE v" APP_VERSION, width - 4);
    attroff(A_BOLD);
    mvprintw(3, 2, "You: %c    Turn: %c", ctx->my_symbol, ctx->current_turn);
    mvaddnstr(4, 2, ctx->status_msg, width - 4);
    mvprintw(6, 2, "Board: %dx%d    Win: %d in a row", ctx->n, ctx->n, ctx->k);

    if (!ctx->game_started) {
        mvaddnstr(BOARD_Y, BOARD_X, "Waiting for another player...", width - 4);
    } else {
        int digits = 1;
        for (int value = ctx->n * ctx->n - 1; value >= 10; value /= 10) ++digits;
        ctx->cell_width = digits + 2;
        if (ctx->cell_width < 4) ctx->cell_width = 4;
        ctx->visible_rows = height - BOARD_Y - 4;
        if (ctx->visible_rows > ctx->n) ctx->visible_rows = ctx->n;
        ctx->visible_columns = (width - BOARD_X - 2) / ctx->cell_width;
        if (ctx->visible_columns > ctx->n) ctx->visible_columns = ctx->n;
        /* Մեծ դաշտի տեսանելի հատվածը հետևում է cursor-ին։ */
        if (ctx->cursor_y < ctx->view_row) ctx->view_row = ctx->cursor_y;
        if (ctx->cursor_y >= ctx->view_row + ctx->visible_rows)
            ctx->view_row = ctx->cursor_y - ctx->visible_rows + 1;
        if (ctx->cursor_x < ctx->view_column) ctx->view_column = ctx->cursor_x;
        if (ctx->cursor_x >= ctx->view_column + ctx->visible_columns)
            ctx->view_column = ctx->cursor_x - ctx->visible_columns + 1;
        if (ctx->view_row + ctx->visible_rows > ctx->n) ctx->view_row = ctx->n - ctx->visible_rows;
        if (ctx->view_column + ctx->visible_columns > ctx->n) ctx->view_column = ctx->n - ctx->visible_columns;
        for (int r = 0; r < ctx->visible_rows; ++r) {
            for (int c = 0; c < ctx->visible_columns; ++c) {
                int row = ctx->view_row + r;
                int column = ctx->view_column + c;
                int index = row * ctx->n + column;
                char value = ctx->board[index];
                char label[16];
                if (value == '.') snprintf(label, sizeof(label), "%d", index);
                else snprintf(label, sizeof(label), "%c", value);
                int attributes = colors_enabled ? COLOR_PAIR(value == 'X' ? 1 : value == 'O' ? 2 : 3) : 0;
                if (row == ctx->cursor_y && column == ctx->cursor_x) attributes |= A_REVERSE;
                attron(attributes);
                mvprintw(BOARD_Y + r, BOARD_X + c * ctx->cell_width,
                         "[%*s]", ctx->cell_width - 2, label);
                attroff(attributes);
            }
        }
        if (ctx->visible_rows < ctx->n || ctx->visible_columns < ctx->n)
            mvprintw(height - 4, 2, "View follows cursor: row %d, col %d", ctx->cursor_y, ctx->cursor_x);
    }
    mvaddnstr(height - 2, 2, "Arrows/WASD: move | Enter/Space/Click: place", width - 4);
    mvaddnstr(height - 1, 2, "0-9: place in cell | R: rematch | Q: quit", width - 4);
    present_screen();
}

static bool handle_key(ClientContext *ctx, int key, bool *quit) {
    if (key == 'q' || key == 'Q') { *quit = true; return true; }
    if (key == KEY_RESIZE) return true;
    if (key == 'r' || key == 'R') return client_request_rematch(ctx);
    if (!ctx->game_started) return true;
    if (key == KEY_UP || key == 'w' || key == 'W') {
        if (ctx->cursor_y > 0) --ctx->cursor_y;
    } else if (key == KEY_DOWN || key == 's' || key == 'S') {
        if (ctx->cursor_y < ctx->n - 1) ++ctx->cursor_y;
    } else if (key == KEY_LEFT || key == 'a' || key == 'A') {
        if (ctx->cursor_x > 0) --ctx->cursor_x;
    } else if (key == KEY_RIGHT || key == 'd' || key == 'D') {
        if (ctx->cursor_x < ctx->n - 1) ++ctx->cursor_x;
    } else if (key >= '0' && key <= '9') {
        int index = key - '0';
        if (index < ctx->n * ctx->n) {
            ctx->cursor_y = index / ctx->n;
            ctx->cursor_x = index % ctx->n;
            return client_request_move(ctx);
        }
    } else if (key == '\n' || key == '\r' || key == KEY_ENTER || key == ' ') {
        return client_request_move(ctx);
    } else if (key == KEY_MOUSE) {
        MEVENT event;
        if (getmouse(&event) == OK && (event.bstate & BUTTON1_PRESSED) &&
            event.y >= BOARD_Y && event.y < BOARD_Y + ctx->visible_rows &&
            event.x >= BOARD_X && event.x < BOARD_X + ctx->visible_columns * ctx->cell_width) {
            /* Կիսաբաց սահմանները թույլ չեն տալիս մի click-ով երկու վանդակ ընտրել։ */
            ctx->cursor_y = ctx->view_row + event.y - BOARD_Y;
            ctx->cursor_x = ctx->view_column + (event.x - BOARD_X) / ctx->cell_width;
            return client_request_move(ctx);
        }
    }
    return true;
}

static bool read_messages(ClientContext *ctx) {
    for (int batch = 0; batch < 16; ++batch) {
        ssize_t count = net_receive(&ctx->net);
        if (count == -2) return true;
        if (count <= 0) return false;
        char line[MAX_PROTOCOL_LINE + 1];
        int result;
        while ((result = net_next_line(&ctx->net, line, sizeof(line))) == 1)
            if (!handle_message(ctx, line)) return false;
        if (result < 0) return false;
    }
    return true;
}

static void usage(const char *program) {
    printf("Usage: %s [--ip 127.0.0.1] [--port 53133] [--n 3] [--k 3]\n"
           "Rules: 3 <= K <= N <= %d. The X player's rules are used.\n", program, MAX_BOARD_SIZE);
}

int main(int argc, char **argv) {
    const char *ip = DEFAULT_IP;
    int port = DEFAULT_PORT, n = 3, k = 3;
    for (int i = 1; i < argc; ++i) {
        const char *option = argv[i];
        if (strcmp(option, "--help") == 0) { usage(argv[0]); return 0; }
        if (strcmp(option, "--version") == 0) { puts("Tic Tac Toe client " APP_VERSION); return 0; }
        if (i + 1 >= argc) { usage(argv[0]); return 1; }
        const char *value = argv[++i];
        if (strcmp(option, "--ip") == 0) ip = value;
        else if (strcmp(option, "--port") == 0) {
            if (!protocol_parse_ints(value, &port, 1) || port < 1 || port > 65535) {
                fprintf(stderr, "Invalid port.\n"); return 1;
            }
        } else if (strcmp(option, "--n") == 0) {
            if (!protocol_parse_ints(value, &n, 1)) { fprintf(stderr, "Invalid N.\n"); return 1; }
        } else if (strcmp(option, "--k") == 0) {
            if (!protocol_parse_ints(value, &k, 1)) { fprintf(stderr, "Invalid K.\n"); return 1; }
        } else { usage(argv[0]); return 1; }
    }
    if (!protocol_valid_rules(n, k)) {
        fprintf(stderr, "Rules must satisfy 3 <= K <= N <= %d.\n", MAX_BOARD_SIZE); return 1;
    }
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "Run the client in an interactive terminal.\n"); return 1;
    }
    int fd = net_connect_ipv4(ip, port);
    if (fd < 0) { perror("connect"); return 1; }
    (void)signal(SIGPIPE, SIG_IGN);
    struct sigaction action = {0};
    action.sa_handler = stop_client;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGTERM, &action, NULL);
    (void)setlocale(LC_ALL, "");
    if (!initscr()) { close(fd); fprintf(stderr, "Could not initialize terminal.\n"); return 1; }
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    wtimeout(stdscr, 0);
    /* Pending input-ի պատճառով ncurses-ը չպետք է հետաձգի remote STATE-ի նկարչությունը։ */
    (void)typeahead(-1);
    (void)curs_set(0);
    (void)set_escdelay(25);
    mouseinterval(0);
    (void)mousemask(BUTTON1_PRESSED, NULL);
    colors_enabled = has_colors();
    if (colors_enabled) {
        start_color();
        use_default_colors();
        init_pair(1, COLOR_RED, -1);
        init_pair(2, COLOR_CYAN, -1);
        init_pair(3, COLOR_GREEN, -1);
    }
    ClientContext ctx;
    client_context_init(&ctx, fd, n, k);
    bool quit = false, dirty = true, buffered_keys = false;
    int exit_code = 0;
    const char *failure = NULL;
    while (!quit && !stopping) {
        if (dirty) { draw_ui(&ctx); dirty = false; }
        struct pollfd events[2] = {
            {.fd = fd, .events = (short)(POLLIN | (net_has_output(&ctx.net) ? POLLOUT : 0))},
            {.fd = STDIN_FILENO, .events = POLLIN}
        };
        bool input_interrupted = false;
        int ready = poll(events, 2, buffered_keys ? 0 : 50);
        if (ready < 0) {
            if (errno == EINTR) {
                /* SIGWINCH-ից հետո getch()-ը կարող է վերադարձնել KEY_RESIZE։ */
                dirty = input_interrupted = true;
            } else {
                failure = "Could not poll connection."; exit_code = 1; break;
            }
        }
        if (events[0].revents & POLLIN) {
            if (!read_messages(&ctx)) { failure = "Server disconnected or sent an invalid message."; exit_code = 1; break; }
            /* Նախ նկարում ենք ստացած STATE-ը, հետո միայն զբաղվում ստեղնաշարով։ */
            draw_ui(&ctx);
            dirty = false;
        }
        if (events[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            failure = "Server disconnected."; exit_code = 1; break;
        }
        if (events[1].revents & (POLLERR | POLLHUP | POLLNVAL)) { quit = true; break; }
        /* Պարապ keyboard-ի getch()-ը ցանցային թարմացումների ճանապարհին չենք կանչում։
         * 64 ստեղնից հետո հիշում ենք հնարավոր մնացորդը, որպեսզի ncurses-ի ներքին
         * buffer-ը ևս դատարկվի՝ առանց նոր ֆիզիկական ստեղնի սպասելու։ */
        if ((events[1].revents & POLLIN) || buffered_keys || input_interrupted) {
            buffered_keys = false;
            wtimeout(stdscr, 0);
            for (int processed = 0; processed < 64; ++processed) {
                int key = getch();
                if (key == ERR) break;
                dirty = true;
                if (!handle_key(&ctx, key, &quit)) { ctx.net.failed = true; break; }
                if (quit) break;
                if (processed == 63) buffered_keys = true;
            }
        }
        if (ctx.net.failed || !net_flush(&ctx.net)) {
            failure = "Could not send to server."; exit_code = 1; break;
        }
        if (dirty && !quit) { draw_ui(&ctx); dirty = false; }
    }
    if (!ctx.net.failed) {
        (void)net_queuef(&ctx.net, "%s", CMD_QUIT);
        (void)net_flush(&ctx.net);
    }
    endwin();
    close(fd);
    if (failure) fprintf(stderr, "%s\n", failure);
    return exit_code;
}
