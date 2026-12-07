
cmake -S . -B build -G Ninja && 
cmake --build build -j10 &&
cmake --install build --prefix ~/.local
