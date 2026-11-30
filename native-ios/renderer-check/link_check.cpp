// ゲーム・ディスク・画面なし。iPhone SDKでの厳格な結合を確認するための入口。
#include "mtl/glmtl.h"
int main() {
    glmtl::InitInfo info{};
    if(!glmtl::init(info)) return 2;
    const bool active=glmtl::active();
    glmtl::shutdown();
    return active ? 0 : 3;
}
