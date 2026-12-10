#ifndef HUSH_FFMPEG_TYPES_HPP
#define HUSH_FFMPEG_TYPES_HPP

extern "C"
{
#include <libavcodec/avcodec.h>

#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
};

#include <cstdio>
#include <memory>
#include <string>

namespace hush
{
struct frame_deleter
{
    void operator()(AVFrame *frame) const noexcept { av_frame_free(&frame); }
};

struct packet_deleter
{
    void operator()(AVPacket *packet) const noexcept
    {
        av_packet_free(&packet);
    }
};

struct codec_context_deleter
{
    void operator()(AVCodecContext *c) const noexcept
    {
        avcodec_free_context(&c);
    }
};

struct file_deleter
{
    void operator()(FILE *file) const noexcept { fclose(file); }
};

// .get() returns raw pointer without transferring ownership
// .reset() free the resource and becomes empty
// .reset(ptr) frees the old resource and owns the new one
// .release() gives up ownership wihtout freeing the reseource and returns the
// raw pointer
// std::move() enables ownership transfer to another smart pointer

using frame_ptr = std::unique_ptr<AVFrame, frame_deleter>;
using packet_ptr = std::unique_ptr<AVPacket, packet_deleter>;
using codec_context_ptr =
    std::unique_ptr<AVCodecContext, codec_context_deleter>;
using file_ptr = std::unique_ptr<FILE, file_deleter>;

}; // namespace hush

#endif // HUSH_FFMPEG_TYPES_HPP
