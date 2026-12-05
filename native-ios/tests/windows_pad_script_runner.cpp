#include "pad_script.h"
#include <cstdio>

int main() {
    OrrePadScript script;
    size_t entry = 0;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "PAD入力検査失敗 (%d)\n", __LINE__); return 1; } } while (0)
    CHECK(script.load("# 通常のPAD記録\r\n10:0100, 12:0200\r\n30-38:80020:-128:127", entry));
    CHECK(script.sample(9).connected && !script.sample(9).buttons);
    CHECK(script.sample(10).buttons == ORRE_PAD_A && script.sample(10).analog_a == 255);
    CHECK(script.sample(12).buttons == ORRE_PAD_A);
    CHECK(script.sample(16).buttons == ORRE_PAD_B && !script.sample(18).buttons);
    const auto held = script.sample(37);
    CHECK(held.buttons == ORRE_PAD_R && held.right == 255 && held.stick_x == -128 &&
          held.stick_y == 127 && held.substick_x == 100);
    CHECK(!script.sample(38).buttons && !script.sample(90).stick_y);
    CHECK(!script.load("1:A, 2:100:4", entry) && entry == 2);
    CHECK(script.sample(10).buttons == ORRE_PAD_A);
    CHECK(!script.load("0:100", entry) && entry == 1);
    CHECK(!script.load("6-6:200", entry) && entry == 1);
    CHECK(!script.load("1:4000", entry) && entry == 1);
    CHECK(!script.load("1:100:0:-129", entry) && entry == 1);
    CHECK(!script.load("18446744073709551614:100", entry) && entry == 1);
    CHECK(script.load("\xef\xbb\xbf" "1:0100\r\n", entry) && script.sample(1).buttons == ORRE_PAD_A);
    CHECK(script.load("", entry) && script.sample(30).connected && !script.sample(30).buttons);
    std::puts("PAD入力の押下・解放、重複時の優先、スティック、範囲外の拒否を確認しました。");
#undef CHECK
}
