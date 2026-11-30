/* 原作素材を含まない。x32のva_listをbefix経由でApple ARM64へ変換する試験。 */
typedef unsigned int u32;
typedef unsigned long long u64;
static u32 datum = 0x10203040;
static int integers(int n, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    int result = 0;
    for (int i = 0; i < n; ++i) result += __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return result;
}
static int mixed(int tag, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, tag);
    int a = __builtin_va_arg(ap, int);
    double b = __builtin_va_arg(ap, double);
    const u32 *p = __builtin_va_arg(ap, const u32 *);
    u64 wide = __builtin_va_arg(ap, u64);
    __builtin_va_end(ap);
    return tag == 3 && a == -9 && b == 3.25 && *p == 0x10203040 && wide == 0x123456789abcdef0ULL;
}
static int copies(int tag, ...) {
    __builtin_va_list a, b;
    __builtin_va_start(a, tag); __builtin_va_copy(b, a);
    int first = __builtin_va_arg(a, int), other = __builtin_va_arg(b, int);
    int second = __builtin_va_arg(a, int), last = __builtin_va_arg(b, int);
    __builtin_va_end(b); __builtin_va_end(a);
    return first == 19 && other == 19 && second == 23 && last == 23;
}
static int nested(int tag, ...) {
    __builtin_va_list ap; __builtin_va_start(ap, tag);
    int x = __builtin_va_arg(ap, int);
    int y = integers(4, x, 3, 4, 5);
    __builtin_va_end(ap); return y;
}
__attribute__((noinline)) static u32 read_pointer(const u32 *p) { return *p; }
u32 orre_variadic_probe_case(u32 which) {
    switch (which) {
    case 0: return integers(10, 1,2,3,4,5,6,7,8,9,10) == 55;
    case 1: return integers(3, -7, 0, 5) == -2;
    case 2: return mixed(3, -9, 3.25, &datum, 0x123456789abcdef0ULL);
    case 3: return copies(0, 19, 23);
    case 4: return nested(0, 2) == 14;
    case 5: return integers(0) == 0;
    case 6: { u32 local = 0xa1b2c3d4; return read_pointer(&local) == 0xa1b2c3d4; }
    default: return 0;
    }
}
u32 orre_variadic_probe_stack_address(void) { volatile u32 local = 1; return (u32)&local; }
