#include "game_subset.h"
#include "guest_window.h"
#include <stdio.h>
int main(void) {
    char message[3072];
    for (int i = 0; i < 2; ++i) {
        if (!orre_native_full_self_test(message, sizeof(message))) { puts(message); return 1; }
        puts(message);
        if (orre_guest_base != 0) { puts("検証後もデータ領域が残っています"); return 1; }
    }
    return 0;
}
