// 既存host/sms_compat.cと同じホスト互換契約。成功を返す仮実装は作らない。
// ここで使う三角関数はホストlibm。DOLのMSLとのビット単位の一致を表すものではない。
#include <cmath>
#include <cstdio>
#include <cstdlib>
extern "C" float sms_msl_sinf(float value) { return std::sin(value); }
extern "C" float sms_msl_cosf(float value) { return std::cos(value); }
extern "C" void port_ptr32_trap(const void *pointer) {
    std::fprintf(stderr,"32bitスロットへ格納できないポインターです: %p\n",pointer);
    std::abort();
}
