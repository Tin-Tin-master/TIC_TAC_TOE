# Network Tic Tac Toe v1.0.1

Play head-to-head in a Linux terminal. A C11 server pairs players in up to ten independent rooms and checks every move. The first player chooses the board size and the number of marks needed in a row to win. The default is classic 3×3 Tic Tac Toe, and boards can be as large as 32×32.

[Հայերեն ուղեցույց](README.hy.md)

## Build and play locally

Use a C11 compiler, GNU Make, `pkg-config` and the ncurses development headers and library. On NixOS, run `nix-shell` in the project directory to load the tools in [shell.nix](shell.nix). Build the TCP server and ncurses client together.

```sh
make
```

Open three terminals in the project directory and run the commands in order.

| Terminal | Command |
| --- | --- |
| Server | `./server --bind 127.0.0.1` |
| Player X | `./client` |
| Player O | `./client` |

The clients connect to `127.0.0.1:53133` by default. The explicit bind address keeps this game on the local machine. To use a different port, add the same `--port` value to all three commands.

To play four in a row on a 7×7 board, start the first client with `./client --n 7 --k 4`. The rules require `3 <= K <= N <= 32`. Both players receive the chosen rules and X moves first.

## Controls

| Input | Action |
| --- | --- |
| Arrow keys or WASD | Move the cursor |
| Enter, Space or left click | Play a move |
| 0–9 | Play directly in a cell with that number |
| R | Request or accept a rematch after a game |
| Q | Quit |

Use a terminal at least 36 columns wide and 15 rows high. Larger boards scroll with the cursor. The server detects wins horizontally, vertically and along both diagonals. For a rematch, both players press R. If one player leaves, the other becomes X and can wait for a new opponent in the same client.

## Tests

Run `make test` with Python 3 installed. The Python tests use the standard library, local TCP sockets and Linux pseudoterminals. No desktop session is required.

For a Release build with CMake 3.20 or newer, install Python 3 before configuring so CTest registers all three suites.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### Verified on NixOS

Both `make test` and the three CTest suites passed with GCC 15.3, ncurses 6.6, Python 3.13 and CMake 4.1.

| Suite | Coverage |
| --- | --- |
| [Core](tests/test_core.c) | All 5,478 reachable 3×3 states, larger boards, TCP buffering and client state |
| [Server](tests/test_server.py) | 12 tests covering move validation, results, rematches, disconnects and room isolation |
| [Terminal client](tests/test_client_pty.py) | 3 tests covering keyboard, mouse, resize and remote updates while the keyboard is idle |

A separate local playthrough used two real clients and the server from each build. Both screens showed an X win and a draw after a rematch. The remaining player also started a new game with a replacement opponent without restarting the client.

[Protocol reference](docs/PROTOCOL.md) · [Original release validation](docs/VALIDATION.md) · [Changelog](CHANGELOG.md)
