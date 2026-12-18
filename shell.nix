{ pkgs ? import <nixpkgs> {} }:

pkgs.mkShell {
  packages = with pkgs; [ gcc gnumake cmake pkg-config ncurses python3 ];
  shellHook = ''
    echo "Tic Tac Toe: make, make test, or cmake -S . -B build"
  '';
}
