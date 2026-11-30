#include "game_gx_probe.h"
#include <cstdio>
int main(int argc,char **argv) {
    if(argc!=2)return 2;unsigned char rgba[64*64*4];char message[2048]{};
    int code=orre_game_gx_test(argv[1],rgba,sizeof(rgba),message,sizeof(message));std::puts(message);return code;
}
