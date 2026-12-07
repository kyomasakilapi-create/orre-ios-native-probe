// XDの変換済み呼出しは、ゲストのR・G・B・Aを上位から詰めた整数を渡す。
// ネイティブAPIに渡す構造体の各成分を、ホストの配置順に依存せず復元する。
static GXColor xdColor(u32 rgba) {
    return {u8(rgba >> 24), u8(rgba >> 16), u8(rgba >> 8), u8(rgba)};
}

static s16 xdSignedColor(u64 component) {
    const u16 bits = u16(component);
    return s16(int(bits) - (bits & 0x8000 ? 0x10000 : 0));
}

extern "C" void orre_xd_GXInitLightColor(GXLightObj *light, u32 rgba) {
    GXInitLightColor(light, xdColor(rgba));
}

extern "C" void orre_xd_GXSetChanAmbColor(GXChannelID channel, u32 rgba) {
    GXSetChanAmbColor(channel, xdColor(rgba));
}

extern "C" void orre_xd_GXSetChanMatColor(GXChannelID channel, u32 rgba) {
    GXSetChanMatColor(channel, xdColor(rgba));
}

extern "C" void orre_xd_GXSetTevColor(GXTevRegID index, u32 rgba) {
    GXSetTevColor(index, xdColor(rgba));
}

extern "C" void orre_xd_GXSetTevKColor(GXTevKColorID index, u32 rgba) {
    GXSetTevKColor(index, xdColor(rgba));
}

extern "C" void orre_xd_GXSetTevColorS10(GXTevRegID index, u64 rgba) {
    GXSetTevColorS10(index, {xdSignedColor(rgba >> 48), xdSignedColor(rgba >> 32),
                             xdSignedColor(rgba >> 16), xdSignedColor(rgba)});
}

extern "C" void orre_xd_GXSetFog(GXFogType type, f32 start, f32 end, f32 nearZ, f32 farZ, u32 rgba) {
    GXSetFog(type, start, end, nearZ, farZ, xdColor(rgba));
}
