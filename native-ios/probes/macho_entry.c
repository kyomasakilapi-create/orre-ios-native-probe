/* SDKを使わずリンク構造だけを検証する入口。iPhoneへ配布するアプリではない。 */
unsigned long long orre_guest_base;
extern unsigned int orre_probe_null(void *);
int orre_probe_entry(void) { return orre_probe_null((void *)0) != 1; }
