#include "disc_reader.h"
#include <stdio.h>
int main(void) {
    char message[512];
    int success = orre_disc_reader_self_test(message, sizeof(message));
    puts(message);
    return success ? 0 : 1;
}
