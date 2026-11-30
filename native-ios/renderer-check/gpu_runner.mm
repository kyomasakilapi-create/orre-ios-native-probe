#include "gpu_probe.h"
#include <cstdio>
int main(int argc,char **argv) {
    if(argc!=2) return 2;
    char message[2048];
    const int code=orre_existing_gpu_test(argv[1],message,sizeof(message));
    std::puts(message);
    return code;
}
