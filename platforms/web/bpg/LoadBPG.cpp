// Web adapter for the private libbpg build. The Web mask callback provides
// only one byte per pixel and must receive a completion event for each row.
#include "tjsCommHead.h"
#include "GraphicsLoaderIntf.h"
#include "MsgIntf.h"
#include "tjsDictionary.h"
#include "tvpgl.h"
#include <climits>
#include <memory>

extern "C" {
#include <libbpg.h>
}

namespace {
BPGImageInfo ParseBPGHeader(const uint8_t *header, int size) {
    BPGImageInfo info{};
    if(bpg_decoder_get_info_from_buf(&info, nullptr, header, size) < 0 ||
       !info.width || !info.height || info.width > INT_MAX / 4 / info.height)
        TVPThrowExceptionMessage(TJS_W("Invalid BPG header"));
    return info;
}
}

void TVPLoadBPG(void *, void *callbackdata, tTVPGraphicSizeCallback sizecallback,
                tTVPGraphicScanLineCallback scanlinecallback,
                tTVPMetaInfoPushCallback, tTJSBinaryStream *src, tjs_int,
                tTVPGraphicLoadMode mode) {
    if(mode == glmPalettized)
        TVPThrowExceptionMessage(TJS_W("BPG does not support palettized images"));
    const auto start = src->GetPosition();
    const auto size = src->GetSize() - start;
    if(size > INT_MAX)
        TVPThrowExceptionMessage(TJS_W("BPG file too large"));
    std::unique_ptr<uint8_t[]> data(new uint8_t[size]);
    src->ReadBuffer(data.get(), size);
    const auto info = ParseBPGHeader(data.get(), size);

    std::unique_ptr<BPGDecoderContext, decltype(&bpg_decoder_close)> decoder(
        bpg_decoder_open(), bpg_decoder_close);
    if(!decoder || bpg_decoder_decode(decoder.get(), data.get(), size) < 0 ||
       bpg_decoder_start(decoder.get(), BPG_OUTPUT_FORMAT_RGBA32) < 0)
        TVPThrowExceptionMessage(TJS_W("Invalid BPG image"));

    const bool gray = mode == glmGrayscale;
    sizecallback(callbackdata, info.width, info.height,
                 gray ? gpfLuminance : (info.has_alpha ? gpfRGBA : gpfRGB));
    std::unique_ptr<tjs_uint32[]> row(gray ? new tjs_uint32[info.width] : nullptr);
    for(uint32_t y = 0; y < info.height; ++y) {
        auto *dst = static_cast<tjs_uint8 *>(scanlinecallback(callbackdata, y));
        if(!dst)
            break;
        void *rgba = gray ? static_cast<void *>(row.get()) : dst;
        if(bpg_decoder_get_line(decoder.get(), rgba) < 0)
            TVPThrowExceptionMessage(TJS_W("Invalid BPG scanline"));
        if(gray)
            TVPBLConvert32BitTo8Bit(dst, row.get(), info.width);
        scanlinecallback(callbackdata, -1);
    }
}

void TVPLoadHeaderBPG(void *, tTJSBinaryStream *src, iTJSDispatch2 **dic) {
    uint8_t header[BPG_DECODER_INFO_BUF_SIZE];
    const auto size = src->Read(header, sizeof(header));
    const auto info = ParseBPGHeader(header, size);
    *dic = TJSCreateDictionaryObject();
    tTJSVariant value(static_cast<tjs_int32>(info.width));
    (*dic)->PropSet(TJS_MEMBERENSURE, TJS_W("width"), nullptr, &value, *dic);
    value = static_cast<tjs_int32>(info.height);
    (*dic)->PropSet(TJS_MEMBERENSURE, TJS_W("height"), nullptr, &value, *dic);
    value = info.has_alpha ? 32 : 24;
    (*dic)->PropSet(TJS_MEMBERENSURE, TJS_W("bpp"), nullptr, &value, *dic);
}
