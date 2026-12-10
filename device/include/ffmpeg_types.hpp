#ifndef HUSH_FFMPEG_TYPES_HPP
#define HUSH_FFMPEG_TYPES_HPP

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
};

#include <cstdio>
#include <memory>

namespace hush
{
struct frame_deleter
{
    void operator()(AVFrame *frame) const noexcept { av_frame_free(&frame); }
};

struct packet_deleter
{
    void operator()(AVPacket *packet) const noexcept { av_packet_free(&packet); }
};

struct codec_context_deleter
{
    void operator()(AVCodecContext *c) const noexcept { avcodec_free_context(&c); }
};

struct file_deleter
{
    void operator()(FILE *file) const noexcept { fclose(file); }
};

struct format_context_deleter
{
    void operator()(AVFormatContext *s) { avformat_free_context(s); }
};

struct io_context_deleter
{
    void operator()(AVIOContext *s) { avio_closep(&s); }
};

// .get() returns raw pointer without transferring ownership
// .reset() free the resource and becomes empty
// .reset(ptr) frees the old resource and owns the new one
// .release() gives up ownership wihtout freeing the reseource and returns the raw pointer
// std::move() enables ownership transfer to another smart pointer

using frame_ptr          = std::unique_ptr<AVFrame, frame_deleter>;
using packet_ptr         = std::unique_ptr<AVPacket, packet_deleter>;
using codec_context_ptr  = std::unique_ptr<AVCodecContext, codec_context_deleter>;
using file_ptr           = std::unique_ptr<FILE, file_deleter>;
using format_context_ptr = std::unique_ptr<AVFormatContext, format_context_deleter>;
using io_context_ptr     = std::unique_ptr<AVIOContext, io_context_deleter>;

}; // namespace hush

#endif // HUSH_FFMPEG_TYPES_HPP
