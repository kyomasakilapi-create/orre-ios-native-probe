// The game's GX state writer reads the guest object as big-endian hardware words.
namespace gx { const void *canonicalMemoryPointer(const void *pointer); }

namespace {
uint32_t textureWord(const void *object, unsigned offset) {
    uint32_t word;
    memcpy(&word, static_cast<const uint8_t *>(object) + offset, sizeof word);
    return __builtin_bswap32(word);
}

void setTextureWord(void *object, unsigned offset, uint32_t value) {
    const uint32_t word = __builtin_bswap32(value);
    memcpy(static_cast<uint8_t *>(object) + offset, &word, sizeof word);
}

uint32_t texturePhysical(const void *data) {
    data = gx::canonicalMemoryPointer(data);
    const uint32_t physical = ptrToPhys(data);
    return physical && physToPtr(physical) == data ? physical : 0;
}

void storeTexture(GXTexObj *guest, const TexObjInt &native, void *image) {
    memset(guest, 0, sizeof *guest);
    setTextureWord(guest, 0, native.mode0);
    setTextureWord(guest, 4, native.mode1);
    setTextureWord(guest, 8, native.image0);
    setTextureWord(guest, 12, texturePhysical(image) >> 5);
    setTextureWord(guest, 20, native.fmt);
    setTextureWord(guest, 24, native.tlutName);
    reinterpret_cast<uint8_t *>(guest)[31] = (native.mipmap ? 1 : 0) | (native.isCI ? 0 : 2);
}

void importTexture(const GXTexObj *guest, TexObjInt &native) {
    native.mode0 = textureWord(guest, 0);
    native.mode1 = textureWord(guest, 4);
    native.image0 = textureWord(guest, 8);
    native.image = physToPtr((textureWord(guest, 12) & 0x1fffff) << 5);
    native.fmt = uint8_t(textureWord(guest, 20));
    native.tlutName = textureWord(guest, 24);
    const uint8_t flags = reinterpret_cast<const uint8_t *>(guest)[31];
    native.mipmap = flags & 1;
    native.isCI = !(flags & 2);
}
}

extern "C" void orre_xd_GXInitTexObj(GXTexObj *object, void *image, u16 width, u16 height,
                                     GXTexFmt format, GXTexWrapMode s, GXTexWrapMode t, u8 mipmap) {
    GXTexObj temporary{};
    GXInitTexObj(&temporary, image, width, height, format, s, t, mipmap);
    storeTexture(object, *reinterpret_cast<TexObjInt *>(&temporary), image);
}

extern "C" void orre_xd_GXInitTexObjCI(GXTexObj *object, void *image, u16 width, u16 height,
                                       GXCITexFmt format, GXTexWrapMode s, GXTexWrapMode t, u8 mipmap, u32 palette) {
    GXTexObj temporary{};
    GXInitTexObjCI(&temporary, image, width, height, format, s, t, mipmap, palette);
    storeTexture(object, *reinterpret_cast<TexObjInt *>(&temporary), image);
}

extern "C" void orre_xd_GXInitTexObjLOD(GXTexObj *object, GXTexFilter min, GXTexFilter mag,
                                        f32 low, f32 high, f32 bias, GXBool clamp, GXBool edge, GXAnisotropy aniso) {
    GXTexObj temporary{};
    auto &native = *reinterpret_cast<TexObjInt *>(&temporary);
    native.mode0 = textureWord(object, 0);
    GXInitTexObjLOD(&temporary, min, mag, low, high, bias, clamp, edge, aniso);
    setTextureWord(object, 0, native.mode0);
    setTextureWord(object, 4, native.mode1);
}

extern "C" void orre_xd_GXInitTexObjWrapMode(GXTexObj *object, GXTexWrapMode s, GXTexWrapMode t) {
    GXTexObj temporary{};
    auto &native = *reinterpret_cast<TexObjInt *>(&temporary);
    native.mode0 = textureWord(object, 0);
    GXInitTexObjWrapMode(&temporary, s, t);
    setTextureWord(object, 0, native.mode0);
}

extern "C" void orre_xd_GXInitTexObjTlut(GXTexObj *object, u32 palette) {
    setTextureWord(object, 24, palette);
}

extern "C" void orre_xd_GXLoadTexObj(GXTexObj *object, GXTexMapID map) {
    GXTexObj temporary{};
    auto &native = *reinterpret_cast<TexObjInt *>(&temporary);
    importTexture(object, native);
    GXLoadTexObj(&temporary, map);
}

extern "C" void orre_xd_GXInitTlutObj(GXTlutObj *object, void *data, GXTlutFmt format, u16 entries) {
    memset(object, 0, sizeof *object);
    setTextureWord(object, 0, uint32_t(format) << 10);
    setTextureWord(object, 4, 0x64000000u | (texturePhysical(data) >> 5));
    auto *bytes = reinterpret_cast<uint8_t *>(object);
    bytes[8] = uint8_t(entries >> 8);
    bytes[9] = uint8_t(entries);
}

extern "C" void orre_xd_GXLoadTlut(GXTlutObj *object, u32 palette) {
    const auto *bytes = reinterpret_cast<const uint8_t *>(object);
    const u16 entries = u16((unsigned(bytes[8]) << 8) | bytes[9]);
    const uint32_t physical = (textureWord(object, 4) & 0x1fffff) << 5;
    void *data = physToPtr(physical);
    if (!data || !entries || !physToPtr(physical + uint32_t(entries)*2 - 1)) return;
    GXTlutObj temporary{};
    GXInitTlutObj(&temporary, data, GXTlutFmt((textureWord(object, 0) >> 10) & 3), entries);
    GXLoadTlut(&temporary, palette);
}
