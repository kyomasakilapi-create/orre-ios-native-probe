#include "fifo_probe.h"
#include <cstdio>
extern "C" int orre_xd_fifo_test(const char *,char *,size_t);
extern "C" unsigned orre_fifo_sdk_checks(void);
extern "C" unsigned orre_fifo_event_checks(void);
extern "C" int orre_fifo_device_test(const char *directory,unsigned char *rgba,size_t bytes,char *message,size_t capacity) {
    if(!directory||!rgba||bytes!=64*64*4||!message||!capacity)return 2;
    char detail[2048]={};int result=orre_xd_fifo_test(directory,detail,sizeof(detail));
    if(result){std::snprintf(message,capacity,"%s",detail);return result;}
    char path[2048];if(std::snprintf(path,sizeof(path),"%s/fifo-wrapped.rgba",directory)>=int(sizeof(path))){std::snprintf(message,capacity,"FIFO画像の保存先が長すぎます。");return 1;}
    FILE *f=std::fopen(path,"rb");if(!f){std::snprintf(message,capacity,"検証したFIFO画像を開けませんでした。");return 1;}
    bool read=std::fread(rgba,1,bytes,f)==bytes;bool exact=std::fgetc(f)==EOF;int closed=std::fclose(f);
    if(!read||!exact||closed){std::snprintf(message,capacity,"FIFO画像の長さまたは読み込み結果が不正です。");return 1;}
    std::snprintf(message,capacity,"%s\nFIFO SDK：%u項目成功。21種類のSDK型・BE出力を確認。\nFIFO通知/保存：%u項目成功。関数表の解決・独自スタック・通知取消・状態の保存と復元を確認。",detail,orre_fifo_sdk_checks(),orre_fifo_event_checks());return 0;
}
