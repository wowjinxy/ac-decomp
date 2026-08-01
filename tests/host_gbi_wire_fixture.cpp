#include <PR/mbi.h>
#include <libforest/gbi_extensions.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <windows.h>

namespace {

Vtx StaticVertices[1] = {};
u8 StaticTexture[32] = {};
u16 StaticTlut[16] = {};

#define TYPED_SEGMENT_MATRIX \
    ((UltraMtx*)(std::uintptr_t)UINT32_C(0x0D000000))

Gfx StaticDisplayList[] = {
    gsSPVertex(StaticVertices, 1, 0),
    gsDPSetTextureImage_Dolphin(
        G_IM_FMT_RGBA,
        G_IM_SIZ_16b,
        4,
        4,
        StaticTexture),
    gsDPLoadTLUT_Dolphin(1, 16, 0, StaticTlut),
    gsSPEndDisplayList(),
};

Gfx StaticTypedSegmentDisplayList[] = {
    gsSPMatrix(
        &TYPED_SEGMENT_MATRIX[2],
        G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW),
    gsSPEndDisplayList(),
};

static_assert(sizeof(Gwords) == 8);
static_assert(offsetof(Gwords, w1) == 4);
static_assert(sizeof(Gfx) == 8);
static_assert(sizeof(Gfx[2]) == 16);
static_assert(sizeof(TexRect) == 16);
static_assert(sizeof(Gtexrect) == 16);
static_assert(sizeof(Gtexrect2) == 24);

int Fail(int code, const char* message) {
    std::fprintf(stderr, "host GBI wire fixture %d: %s\n", code, message);
    return code;
}

} // namespace

int main() {
    const std::uintptr_t staticVertexAddress =
        reinterpret_cast<std::uintptr_t>(StaticVertices);
    const std::uintptr_t staticTextureAddress =
        reinterpret_cast<std::uintptr_t>(StaticTexture);
    const std::uintptr_t staticTlutAddress =
        reinterpret_cast<std::uintptr_t>(StaticTlut);

    if (staticVertexAddress == 0 || staticTextureAddress == 0 ||
        staticTlutAddress == 0 || staticVertexAddress > UINT32_MAX ||
        staticTextureAddress > UINT32_MAX || staticTlutAddress > UINT32_MAX) {
        return Fail(1, "fixed-image static data is not in the 32-bit range");
    }

    const u32 expectedVertexW0 =
        _SHIFTL(G_VTX, 24, 8) | _SHIFTL(1, 12, 8) | _SHIFTL(1, 1, 7);
    if (StaticDisplayList[0].words.w0 != expectedVertexW0 ||
        StaticDisplayList[0].words.w1 != static_cast<u32>(staticVertexAddress)) {
        return Fail(2, "static vertex packet is not canonical or lost w1");
    }

    const u32 expectedImageW0 =
        _SHIFTL(G_SETTIMG, 24, 8) | _SHIFTL(G_IM_FMT_RGBA, 21, 3) |
        _SHIFTL(G_IM_SIZ_16b, 19, 2) | _SHIFTL(1, 18, 1) |
        _SHIFTL(0, 10, 8) | _SHIFTL(3, 0, 10);
    if (StaticDisplayList[1].words.w0 != expectedImageW0 ||
        StaticDisplayList[1].words.w1 != static_cast<u32>(staticTextureAddress)) {
        return Fail(3, "static Dolphin image packet is not canonical or lost w1");
    }

    const u32 expectedTlutW0 =
        _SHIFTL(G_LOADTLUT, 24, 8) | _SHIFTL(G_TLUT_DOLPHIN, 22, 2) |
        _SHIFTL(1, 16, 4) | _SHIFTL(16, 0, 14);
    if (StaticDisplayList[2].words.w0 != expectedTlutW0 ||
        StaticDisplayList[2].words.w1 != static_cast<u32>(staticTlutAddress)) {
        return Fail(4, "static Dolphin TLUT packet is not canonical or lost w1");
    }

    const u32 matrixFlags =
        G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW;
    const u32 expectedMatrixW0 =
        _SHIFTL(G_MTX, 24, 8) |
        _SHIFTL((sizeof(UltraMtx) - 1) / 8, 19, 5) |
        _SHIFTL(matrixFlags ^ G_MTX_PUSH, 0, 8);
    if (StaticTypedSegmentDisplayList[0].words.w0 != expectedMatrixW0 ||
        StaticTypedSegmentDisplayList[0].words.w1 != UINT32_C(0x0D000080) ||
        __OSHostIsAddressToken(StaticTypedSegmentDisplayList[0].words.w1)) {
        return Fail(22, "static typed segmented matrix address was not preserved");
    }

    const Gsetimg2* image =
        reinterpret_cast<const Gsetimg2*>(&StaticDisplayList[1]);
    if (image->cmd != G_SETTIMG || image->fmt != G_IM_FMT_RGBA ||
        image->siz != G_IM_SIZ_16b || image->isDolphin != 1 ||
        image->ht != 0 || image->wd != 3 ||
        image->imgaddr != static_cast<u32>(staticTextureAddress)) {
        return Fail(5, "little-endian Dolphin image field view is not canonical");
    }

    const Gloadtlut_dolphin* tlut =
        reinterpret_cast<const Gloadtlut_dolphin*>(&StaticDisplayList[2]);
    if (tlut->cmd != G_LOADTLUT || tlut->type != G_TLUT_DOLPHIN ||
        tlut->tlut_name != 1 || tlut->count != 16 ||
        tlut->tlut_addr != static_cast<u32>(staticTlutAddress)) {
        return Fail(12, "little-endian Dolphin TLUT field view is not canonical");
    }

    Gfx tilePacket = {};
    gDPSetTile_Dolphin(&tilePacket, 10, 5, 9, 2, 1, 3, 4);
    const u32 expectedTileW0 =
        _SHIFTL(G_SETTILE_DOLPHIN, 24, 8) | _SHIFTL(10, 20, 4) |
        _SHIFTL(5, 16, 3) | _SHIFTL(9, 12, 4) | _SHIFTL(2, 10, 2) |
        _SHIFTL(1, 8, 2) | _SHIFTL(3, 4, 4) | _SHIFTL(4, 0, 4);
    const Gsettile_dolphin* tile =
        reinterpret_cast<const Gsettile_dolphin*>(&tilePacket);
    if (tilePacket.words.w0 != expectedTileW0 || tilePacket.words.w1 != 0 ||
        tile->cmd != G_SETTILE_DOLPHIN || tile->dol_fmt != 10 ||
        tile->tile != 5 || tile->tlut_name != 9 || tile->wrap_s != 2 ||
        tile->wrap_t != 1 || tile->shift_s != 3 || tile->shift_t != 4) {
        return Fail(13, "Dolphin tile word or field view is not canonical");
    }

    Gfx tileSizePacket = {};
    gDPSetTileSize_Dolphin(&tileSizePacket, 6, 0x123, 0x234, 17, 33);
    const Gsettilesize_Dolphin* tileSize =
        reinterpret_cast<const Gsettilesize_Dolphin*>(&tileSizePacket);
    if (tileSize->cmd != G_SETTILESIZE || tileSize->sl != 0x123 ||
        tileSize->slen != 16 || tileSize->isDolphin != 1 ||
        tileSize->tile != 6 || tileSize->tl != 0x234 ||
        tileSize->tlen != 32) {
        return Fail(14, "Dolphin tile-size field view is not canonical");
    }

    Gfx colorPacket = {};
    gDPSetPrimColor(&colorPacket, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc);
    if (colorPacket.words.w0 != 0xfa001234U ||
        colorPacket.words.w1 != 0x56789abcU ||
        colorPacket.setcolor.cmd != G_SETPRIMCOLOR ||
        colorPacket.setcolor.prim_min_level != 0x12 ||
        colorPacket.setcolor.prim_level != 0x34 ||
        colorPacket.setcolor.color != 0x56789abcU) {
        return Fail(15, "core color word or field view is not canonical");
    }

    Gfx lowPacket = {};
    const u32 lowAddress = 0x01234567U;
    gDma1p(&lowPacket, 0x12, lowAddress, 0x3456, 0x78);
    if (lowPacket.words.w0 != 0x12783456U ||
        lowPacket.words.w1 != 0x01234567U || lowPacket.dma.cmd != 0x12 ||
        lowPacket.dma.par != 0x78 || lowPacket.dma.len != 0x3456 ||
        lowPacket.dma.addr != 0x01234567U) {
        return Fail(6, "physical wire address or Gdma host field mapping changed");
    }

    Gfx segmentedPacket = {};
    const u32 segmentedAddress = 0x0F123456U;
    gDma1p(&segmentedPacket, 0x12, segmentedAddress, 0x3456, 0x78);
    if (segmentedPacket.words.w1 != segmentedAddress ||
        __OSHostIsAddressToken(segmentedPacket.words.w1)) {
        return Fail(16, "integer segmented wire address was converted into a token");
    }

    Gfx typedSegmentedDmaPacket = {};
    gDma1p(
        &typedSegmentedDmaPacket,
        0x12,
        ((const u8*)(std::uintptr_t)UINT32_C(0x0F000000)) + 0x40,
        0x3456,
        0x78);
    if (typedSegmentedDmaPacket.words.w1 != UINT32_C(0x0F000040) ||
        __OSHostIsAddressToken(typedSegmentedDmaPacket.words.w1)) {
        return Fail(23, "dynamic typed segmented DMA address was converted into a token");
    }

    Gfx typedSegmentedMatrixPacket = {};
    gSPMatrix(
        &typedSegmentedMatrixPacket,
        &TYPED_SEGMENT_MATRIX[2],
        matrixFlags);
    if (typedSegmentedMatrixPacket.words.w0 != expectedMatrixW0 ||
        typedSegmentedMatrixPacket.words.w1 != UINT32_C(0x0D000080) ||
        __OSHostIsAddressToken(typedSegmentedMatrixPacket.words.w1)) {
        return Fail(24, "dynamic typed segmented matrix address was converted into a token");
    }

    Gfx scalarPacket = {};
    gImmp21(&scalarPacket, G_MOVEWORD, 0, 0, -1);
    if (scalarPacket.words.w1 != UINT32_MAX ||
        __OSHostIsAddressToken(scalarPacket.words.w1)) {
        return Fail(7, "non-pointer data was converted into an address token");
    }

    Vtx* highVertex = static_cast<Vtx*>(VirtualAlloc(
        reinterpret_cast<void*>(0x0000000200000000ULL),
        4096,
        MEM_RESERVE | MEM_COMMIT,
        PAGE_READWRITE));
    if (highVertex == nullptr) {
        return Fail(8, "could not reserve high host fixture memory");
    }
    const std::uintptr_t highAddress =
        reinterpret_cast<std::uintptr_t>(highVertex);
    if (highAddress <= UINT32_MAX) {
        return Fail(9, "fixture did not obtain a true high host pointer");
    }

    Gfx directImagePacket = {};
    gSPVertex(&directImagePacket, StaticVertices, 1, 0);
    if (directImagePacket.words.w1 != static_cast<u32>(staticVertexAddress) ||
        __OSHostIsAddressToken(directImagePacket.words.w1)) {
        return Fail(17, "fixed-image dynamic pointer did not remain direct");
    }

    Gfx cachedPacket = {};
    auto* cachedVertex = reinterpret_cast<Vtx*>(0x80123400ULL);
    gSPVertex(&cachedPacket, cachedVertex, 1, 0);
    if (cachedPacket.words.w1 != 0x80123400U ||
        __OSHostIsAddressToken(cachedPacket.words.w1)) {
        return Fail(18, "mapped console pointer did not remain direct");
    }

    Vtx* ambiguousVertex = nullptr;
    for (std::uintptr_t candidate = 0x0F000000ULL;
         candidate < 0x10000000ULL;
         candidate += 0x10000ULL) {
        ambiguousVertex = static_cast<Vtx*>(VirtualAlloc(
            reinterpret_cast<void*>(candidate),
            4096,
            MEM_RESERVE | MEM_COMMIT,
            PAGE_READWRITE));
        if (ambiguousVertex != nullptr) {
            break;
        }
    }
    if (ambiguousVertex == nullptr ||
        (reinterpret_cast<std::uintptr_t>(ambiguousVertex) >> 24) != 0x0FU) {
        return Fail(19, "could not reserve a native 0x0Fxxxxxx fixture pointer");
    }

    Gfx ambiguousPacket = {};
    gSPVertex(&ambiguousPacket, ambiguousVertex, 1, 0);
    if (!__OSHostIsAddressToken(ambiguousPacket.words.w1) ||
        __OSHostDecodeAddress(ambiguousPacket.words.w1) != ambiguousVertex) {
        VirtualFree(ambiguousVertex, 0, MEM_RELEASE);
        return Fail(20, "native 0x0Fxxxxxx pointer was not tokenized correctly");
    }
    const u32 ambiguousToken = ambiguousPacket.words.w1;
    __OSHostReleaseAddress(ambiguousToken);
    if (__OSHostDecodeAddress(ambiguousToken) != nullptr) {
        VirtualFree(ambiguousVertex, 0, MEM_RELEASE);
        return Fail(21, "released low-pointer token remained decodable");
    }
    VirtualFree(ambiguousVertex, 0, MEM_RELEASE);

    Gfx highPacket = {};
    gSPVertex(&highPacket, highVertex, 1, 0);
    if (!__OSHostIsAddressToken(highPacket.words.w1)) {
        return Fail(10, "high host pointer was not encoded as a token");
    }
    if (__OSHostDecodeAddress(highPacket.words.w1) != highVertex ||
        __OSHostDecodeAddress(highPacket.words.w1) != highVertex) {
        return Fail(11, "token decode was not correct and non-destructive");
    }
    __OSHostReleaseAddress(highPacket.words.w1);
    VirtualFree(highVertex, 0, MEM_RELEASE);

    std::printf(
        "host GBI wire fixture passed: Gfx=%zu TexRect=%zu imageBaseData=%08x token=%08x\n",
        sizeof(Gfx),
        sizeof(TexRect),
        static_cast<unsigned>(staticVertexAddress),
        highPacket.words.w1);
    return 0;
}
