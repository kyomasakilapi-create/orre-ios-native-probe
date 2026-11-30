#include "full_test.h"
#include "game_subset.h"
#include "disc_reader.h"
#include "extra_image.h"
#include "guest_stack.h"
#include "runtime_test.h"
#include "thread_test.h"
#include "os_threads_test.h"
#include "alarm_test.h"
#include "idle_test.h"
#include "video_test.h"
#include "gx_copy_test.h"
#include "gx_geometry_test.h"
#include <stdio.h>
#include <string.h>
static int append(char *message,size_t capacity,const char *detail) {
    size_t used=strlen(message),length=strlen(detail),separator=used ? 1 : 0;
    if(length+separator>=capacity-used) {
        snprintf(message,capacity,"検証結果をすべて保持するための領域が足りません。"); return 0;
    }
    if(separator) message[used++]='\n';
    memcpy(message+used,detail,length+1); return 1;
}
int orre_probe_run_all(const char *fixture,char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    message[0]=0;
    if(!fixture) { snprintf(message,capacity,"合成試験ファイルが見つかりません。"); return 0; }
    char detail[2048];
#define RUN(call) do { detail[0]=0; int passed=(call); if(!append(message,capacity,detail) || !passed) return 0; } while(0)
    for(unsigned repeat=0;repeat<2;++repeat) {
        message[0]=0;
        RUN(orre_native_full_self_test(detail,sizeof(detail)));
        RUN(orre_disc_reader_self_test(detail,sizeof(detail)));
        RUN(orre_extra_runtime_self_test(detail,sizeof(detail)));
        RUN(orre_guest_stack_self_test(detail,sizeof(detail)));
        RUN(orre_runtime_services_self_test(fixture,detail,sizeof(detail)));
        RUN(orre_thread_stacks_self_test(detail,sizeof(detail)));
        RUN(orre_os_threads_self_test(detail,sizeof(detail)));
        RUN(orre_alarms_self_test(detail,sizeof(detail)));
        RUN(orre_idle_self_test(detail,sizeof(detail)));
        RUN(orre_video_self_test(detail,sizeof(detail)));
        RUN(orre_gx_copy_self_test(detail,sizeof(detail)));
        RUN(orre_gx_geometry_self_test(detail,sizeof(detail)));
    }
    return append(message,capacity,"全検証を2回実行し、再初期化と解放も確認しました。");
#undef RUN
}
#ifdef ORRE_FULL_TEST_STANDALONE
int main(int argc,char **argv) {
    char message[8192]; if(argc!=2) return 2;
    int ok=orre_probe_run_all(argv[1],message,sizeof(message)); puts(message); return ok ? 0 : 1;
}
#endif
