/* Orreの変換器へ入力する、原作素材を含まない検証用コード。 */
typedef unsigned int u32;

u32 orre_probe_add(u32 *value, u32 delta) {
    *value += delta;
    return *value;
}

u32 orre_probe_guest_address(void *value) {
    return (u32)value;
}

u32 *orre_probe_next(u32 *value) {
    return value + 1;
}

float orre_probe_float_sum(const float *values) {
    return values[0] + values[1];
}

u32 orre_probe_null(void *value) {
    return value == (void *)0;
}

u32 orre_probe_fixed_read(void) {
    return *(volatile u32 *)0x80000000u;
}
