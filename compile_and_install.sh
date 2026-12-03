
cmake -S . -B build -G Ninja && cmake --build build -j10      # -> build/compiler/edaxc
cmake --install build --prefix ~/.local                       # optional: edaxc on PATH
