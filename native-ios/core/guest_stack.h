#ifndef ORRE_GUEST_STACK_H
#define ORRE_GUEST_STACK_H
#include "guest_window.h"
typedef void *(*OrreStackFunction)(void *);
/* Apple ARM64・Windows x64（ORRE_WINDOWS_RUNTIME）の単一ゲストスタック用。
 * 例外伝播・longjmp・再入は未対応。
 * callbackは通常のホストABIで呼ぶ。callbackから変換済みゲーム関数へ入れる。
 * callbackの終了後に元のスタックへ戻る。windowは戻るまで解放しない。 */
int orre_guest_stack_call(OrreGuestWindow *window, OrreStackFunction callback, void *argument,
                         void **result, char *error, size_t capacity);
int orre_guest_stack_self_test(char *message, size_t capacity);
#endif
