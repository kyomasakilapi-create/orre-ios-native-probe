#include "guest_window.h"
#include <stdio.h>
int main(void) {
    char message[1024];
    for (int i = 0; i < 2; ++i) {
        if (!orre_native_self_test(message, sizeof(message))) { puts(message); return 1; }
        puts(message);
        if (orre_guest_base != 0) { puts("データ基点が解放後も残っています"); return 1; }
    }
    return 0;
}
