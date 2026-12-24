#include "fall.h"

int fall_height(int height, int seconds) {
    int left = height - GRAVITY * seconds * seconds / 2;
    return left > 0 ? left : 0;
}
