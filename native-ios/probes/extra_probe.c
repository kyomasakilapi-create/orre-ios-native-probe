/* 原作素材を含まない。元の32bit ABIでコンパイルし、befixと追加配置を通す。 */
typedef unsigned int u32;
static u32 seed = 0x01020304;
static const char message[] = "Orre";
static const char *current = message;
static u32 twice(u32 value) { return value * 2; }
static u32 (*callback)(u32) = twice;
__attribute__((constructor)) static void initialize(void) { seed += 7; }
__attribute__((constructor)) static void initialize_after(void) { seed *= 3; }
u32 orre_extra_probe_read(void) { return seed; }
u32 orre_extra_probe_char(void) { return current[0]; }
u32 orre_extra_probe_pointer(void) { return (u32)current; }
u32 orre_extra_probe_callback(u32 value) { return callback(value); }
