# BPG uses a modified SPS (NAL type 48) that the media player's stock FFmpeg
# cannot decode. Build only the decoder from Bellard's libbpg distribution.
include(FetchContent)
FetchContent_Declare(web_bpg
    URL https://bellard.org/bpg/libbpg-0.9.8.tar.gz
    URL_HASH SHA256=c0788e23bdf1a7d36cb4424ccb2fae4c7789ac94949563c4ad0e2569d3bf0095
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(web_bpg)

set(sources libbpg.c
    libavcodec/hevc_cabac.c libavcodec/hevc_filter.c libavcodec/hevc.c
    libavcodec/hevcpred.c libavcodec/hevc_refs.c libavcodec/hevcdsp.c
    libavcodec/hevc_mvs.c libavcodec/hevc_ps.c libavcodec/hevc_sei.c
    libavcodec/utils.c libavcodec/cabac.c libavcodec/golomb.c libavcodec/videodsp.c
    libavutil/mem.c libavutil/buffer.c libavutil/log2_tab.c libavutil/frame.c
    libavutil/pixdesc.c libavutil/md5.c)
list(TRANSFORM sources PREPEND "${web_bpg_SOURCE_DIR}/")
add_library(krkr2_web_bpg STATIC ${sources})
target_include_directories(krkr2_web_bpg PRIVATE "${web_bpg_SOURCE_DIR}")
target_compile_definitions(krkr2_web_bpg PRIVATE HAVE_AV_CONFIG_H USE_VAR_BIT_DEPTH _GNU_SOURCE)
# The upstream JS-only build omits bpg_decoder_get_info_from_buf.
target_compile_options(krkr2_web_bpg PRIVATE -UEMSCRIPTEN
    -include "${CMAKE_CURRENT_SOURCE_DIR}/private_symbols.h")
# Keep the private libav headers off every other target's include path.
configure_file("${web_bpg_SOURCE_DIR}/libbpg.h" include/libbpg.h COPYONLY)
target_include_directories(krkr2_web_bpg INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/include")
