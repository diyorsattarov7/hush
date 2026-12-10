#include <hush/camera/camera_capture.hpp>

#include <libcamera/control_ids.h>
#include <libcamera/formats.h>
#include <libcamera/libcamera.h>
#include <spdlog/spdlog.h>

#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace hush
{

namespace
{

class dma_buffer_read_guard
{
public:
    explicit dma_buffer_read_guard(const libcamera::FrameBuffer &buffer)
    {
        const auto planes = buffer.planes();

        descriptors_.reserve(planes.size());

        try
        {
            for (const auto &plane : planes)
            {
                const int fd = plane.fd.get();

                if (fd < 0)
                    throw std::runtime_error("Invalid DMA buffer descriptor");

                if (std::find(descriptors_.begin(), descriptors_.end(), fd) != descriptors_.end())
                {
                    continue;
                }

                const auto error = synchronize(fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);

                if (error)
                    throw std::system_error(error, "Failed to begin DMA buffer access");

                descriptors_.push_back(fd);
            }
        }
        catch (...)
        {
            release();
            throw;
        }
    }

    ~dma_buffer_read_guard() noexcept { release(); }

    dma_buffer_read_guard(const dma_buffer_read_guard &)            = delete;
    dma_buffer_read_guard &operator=(const dma_buffer_read_guard &) = delete;

    dma_buffer_read_guard(dma_buffer_read_guard &&)            = delete;
    dma_buffer_read_guard &operator=(dma_buffer_read_guard &&) = delete;

    void finish()
    {
        const auto error = release();

        if (error)
            throw std::system_error(error, "Failed to end DMA buffer access");
    }

private:
    static std::error_code synchronize(int fd, std::uint64_t flags) noexcept
    {
        dma_buf_sync sync{};
        sync.flags = flags;

        int result;

        do
        {
            result = ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
        } while (result < 0 && (errno == EINTR || errno == EAGAIN));

        if (result < 0)
            return {errno, std::generic_category()};

        return {};
    }

    std::error_code release() noexcept
    {
        std::error_code first_error;

        for (auto it = descriptors_.rbegin(); it != descriptors_.rend(); ++it)
        {
            const auto error = synchronize(*it, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);

            if (error && !first_error)
                first_error = error;
        }

        descriptors_.clear();

        return first_error;
    }

    std::vector<int> descriptors_;
};

class mapped_plane
{
public:
    explicit mapped_plane(const libcamera::FrameBuffer::Plane &plane)
    {
        const long page_size = sysconf(_SC_PAGESIZE);

        if (page_size <= 0)
            throw std::runtime_error("Invalid page size");

        if (!plane.fd.isValid() || plane.length == 0 ||
            plane.offset == libcamera::FrameBuffer::Plane::kInvalidOffset)
        {
            throw std::runtime_error("Invalid camera buffer plane");
        }

        const auto offset         = static_cast<std::size_t>(plane.offset);
        const auto aligned_offset = offset - offset % static_cast<std::size_t>(page_size);

        data_offset_ = offset - aligned_offset;
        length_      = data_offset_ + plane.length;

        address_ = mmap(nullptr, length_, PROT_READ, MAP_SHARED, plane.fd.get(),
                        static_cast<off_t>(aligned_offset));

        if (address_ == MAP_FAILED)
            throw std::runtime_error("Failed to map camera buffer");
    }

    ~mapped_plane()
    {
        if (address_ != MAP_FAILED)
            munmap(address_, length_);
    }

    mapped_plane(const mapped_plane &)            = delete;
    mapped_plane &operator=(const mapped_plane &) = delete;

    const std::uint8_t *data() const
    {
        return static_cast<const std::uint8_t *>(address_) + data_offset_;
    }

    std::size_t size() const { return length_ - data_offset_; }

private:
    void *address_           = MAP_FAILED;
    std::size_t length_      = 0;
    std::size_t data_offset_ = 0;
};

} // namespace

struct camera_capture::implementation
{
    libcamera::CameraManager manager;
    std::shared_ptr<libcamera::Camera> camera;

    std::unique_ptr<libcamera::CameraConfiguration> configuration;
    std::unique_ptr<libcamera::FrameBufferAllocator> allocator;

    libcamera::Stream *stream = nullptr;

    std::vector<std::unique_ptr<libcamera::Request>> requests;

    std::vector<std::vector<std::unique_ptr<mapped_plane>>> mappings;

    std::mutex mutex;
    std::condition_variable condition;
    std::vector<libcamera::Request *> completed;
    std::uint64_t dropped_frames = 0;

    camera_config config;

    unsigned int stride = 0;

    bool manager_started = false;
    bool acquired        = false;
    bool connected       = false;
    bool running         = false;
    bool started_once    = false;

    ~implementation()
    {
        stop();

        if (connected)
            camera->requestCompleted.disconnect(this);

        requests.clear();
        mappings.clear();
        allocator.reset();
        configuration.reset();

        if (acquired)
            camera->release();

        camera.reset();

        if (manager_started)
            manager.stop();
    }

    void initialize(const camera_config &value)
    {
        config = value;

        if (config.width <= 0 || config.height <= 0 || config.width % 2 != 0 ||
            config.height % 2 != 0 || config.frame_rate <= 0 || config.buffer_count == 0)
        {
            throw std::invalid_argument("Invalid camera configuration");
        }

        if (manager.start() < 0)
            throw std::runtime_error("Failed to start camera manager");

        manager_started = true;

        const auto cameras = manager.cameras();

        if (cameras.empty())
            throw std::runtime_error("No cameras available");

        camera = cameras.front();

        if (camera->acquire() < 0)
            throw std::runtime_error("Failed to acquire camera");

        acquired = true;

        configuration = camera->generateConfiguration({libcamera::StreamRole::VideoRecording});

        if (!configuration || configuration->empty())
            throw std::runtime_error("Failed to generate camera configuration");

        auto &stream_config = configuration->at(0);

        stream_config.pixelFormat = libcamera::formats::YUV420;

        stream_config.size = {static_cast<unsigned int>(config.width),
                              static_cast<unsigned int>(config.height)};

        stream_config.bufferCount = config.buffer_count;

        const auto status = configuration->validate();

        if (status == libcamera::CameraConfiguration::Invalid)
            throw std::runtime_error("Invalid camera stream configuration");

        if (stream_config.pixelFormat != libcamera::formats::YUV420 ||
            stream_config.size.width != static_cast<unsigned int>(config.width) ||
            stream_config.size.height != static_cast<unsigned int>(config.height))
        {
            throw std::runtime_error("Camera adjusted required format or resolution");
        }

        if (camera->configure(configuration.get()) < 0)
            throw std::runtime_error("Failed to configure camera");

        stream = stream_config.stream();
        stride = stream_config.stride;

        if (!stream || stride < static_cast<unsigned int>(config.width) || stride % 2 != 0)
        {
            throw std::runtime_error("Unsupported camera stream layout");
        }

        allocator = std::make_unique<libcamera::FrameBufferAllocator>(camera);

        if (allocator->allocate(stream) < 0)
            throw std::runtime_error("Failed to allocate camera buffers");

        const auto &buffers = allocator->buffers(stream);

        if (buffers.empty())
            throw std::runtime_error("No camera buffers allocated");

        requests.reserve(buffers.size());
        mappings.reserve(buffers.size());
        completed.reserve(buffers.size());

        for (std::size_t i = 0; i < buffers.size(); i++)
        {
            auto request = camera->createRequest(i);

            if (!request)
                throw std::runtime_error("Failed to create capture request");

            if (request->addBuffer(stream, buffers[i].get()) < 0)
                throw std::runtime_error("Failed to attach capture buffer");

            std::vector<std::unique_ptr<mapped_plane>> planes;

            for (const auto &plane : buffers[i]->planes())
            {
                planes.push_back(std::make_unique<mapped_plane>(plane));
            }

            mappings.push_back(std::move(planes));
            requests.push_back(std::move(request));
        }

        camera->requestCompleted.connect(this, &implementation::request_completed);

        connected = true;

        spdlog::info("Camera initialized: {}", camera->id());

        spdlog::info("Camera configuration: {}x{}, stride={}, buffers={}", config.width,
                     config.height, stride, requests.size());
    }

    void request_completed(libcamera::Request *request)
    {
        std::lock_guard lock(mutex);

        if (!running)
            return;

        completed.push_back(request);

        condition.notify_one();
    }

    void start()
    {
        if (started_once)
            throw std::logic_error("Camera capture cannot be restarted");

        libcamera::ControlList controls(camera->controls());

        const std::int64_t duration = 1000000LL / config.frame_rate;

        if (camera->controls().count(&libcamera::controls::FrameDurationLimits))
        {
            controls.set(libcamera::controls::FrameDurationLimits, {duration, duration});
        }

        if (camera->controls().count(&libcamera::controls::AfMode))
        {
            controls.set(libcamera::controls::AfMode, libcamera::controls::AfModeContinuous);
        }

        if (camera->start(&controls) < 0)
            throw std::runtime_error("Failed to start camera");

        started_once = true;

        {
            std::lock_guard lock(mutex);
            running = true;
        }

        for (const auto &request : requests)
        {
            if (camera->queueRequest(request.get()) < 0)
            {
                stop();

                throw std::runtime_error("Failed to queue capture request");
            }
        }

        spdlog::info("Camera capture started");
    }

    void stop() noexcept
    {
        {
            std::lock_guard lock(mutex);

            if (!running)
                return;

            running = false;
        }

        condition.notify_all();

        // Do not hold the mutex while stopping the camera.
        // libcamera may invoke completion callbacks here.
        camera->stop();

        {
            std::lock_guard lock(mutex);
            completed.clear();
        }
    }

    void copy_frame(const libcamera::Request &request, AVFrame *frame)
    {
        const auto &planes = mappings.at(request.cookie());

        const std::size_t y_stride  = stride;
        const std::size_t uv_stride = stride / 2;

        const std::size_t y_size = y_stride * config.height;

        const std::size_t uv_size = uv_stride * (config.height / 2);

        std::array<const std::uint8_t *, 3> source{};

        if (planes.size() == 3)
        {
            if (planes[0]->size() < y_size || planes[1]->size() < uv_size ||
                planes[2]->size() < uv_size)
            {
                throw std::runtime_error("Camera plane is smaller than expected");
            }

            source = {planes[0]->data(), planes[1]->data(), planes[2]->data()};
        }
        else if (planes.size() == 1)
        {
            if (planes[0]->size() < y_size + 2 * uv_size)
                throw std::runtime_error("Camera buffer is smaller than expected");

            const auto *base = planes[0]->data();

            source = {base, base + y_size, base + y_size + uv_size};
        }
        else
        {
            throw std::runtime_error("Unsupported number of camera planes");
        }

        for (int plane = 0; plane < 3; plane++)
        {
            const int width = plane == 0 ? config.width : config.width / 2;

            const int height = plane == 0 ? config.height : config.height / 2;

            const std::size_t source_stride = plane == 0 ? y_stride : uv_stride;

            for (int row = 0; row < height; row++)
            {
                std::memcpy(frame->data[plane] + row * frame->linesize[plane],
                            source[plane] + row * source_stride, width);
            }
        }
    }

    void requeue_request(libcamera::Request *request)
    {
        request->reuse(libcamera::Request::ReuseBuffers);

        if (camera->queueRequest(request) < 0)
            throw std::runtime_error("Failed to requeue capture request");
    }

    bool read_frame(AVFrame *frame, std::uint64_t &timestamp_ns, std::chrono::milliseconds timeout)
    {
        if (!frame || frame->format != AV_PIX_FMT_YUV420P || frame->width != config.width ||
            frame->height != config.height)
        {
            throw std::invalid_argument("Incompatible destination frame");
        }

        std::vector<libcamera::Request *> pending;

        {
            std::unique_lock lock(mutex);

            if (!condition.wait_for(lock, timeout,
                                    [this] { return !running || !completed.empty(); }))
            {
                return false;
            }

            if (!running)
                return false;

            pending.assign(completed.begin(), completed.end());
            completed.clear();
        }

        libcamera::Request *selected                  = nullptr;
        const libcamera::FrameBuffer *selected_buffer = nullptr;

        for (auto *request : pending)
        {
            const auto *buffer = request->findBuffer(stream);

            const bool valid = request->status() == libcamera::Request::RequestComplete && buffer &&
                               buffer->metadata().status == libcamera::FrameMetadata::FrameSuccess;

            if (!valid)
                continue;

            if (!selected_buffer ||
                buffer->metadata().timestamp > selected_buffer->metadata().timestamp)
            {
                selected        = request;
                selected_buffer = buffer;
            }
        }

        std::uint64_t discarded = 0;

        for (auto *request : pending)
        {
            if (request == selected)
                continue;

            const auto *buffer = request->findBuffer(stream);

            if (request->status() == libcamera::Request::RequestComplete && buffer &&
                buffer->metadata().status == libcamera::FrameMetadata::FrameSuccess)
            {
                ++discarded;
            }

            requeue_request(request);
        }

        if (discarded > 0)
        {
            dropped_frames += discarded;

            spdlog::debug("Discarded {} stale camera frames (total={})", discarded, dropped_frames);
        }

        if (!selected)
            return false;

        if (av_frame_make_writable(frame) < 0)
            throw std::runtime_error("Failed to make destination frame writable");

        dma_buffer_read_guard guard(*selected_buffer);

        copy_frame(*selected, frame);

        guard.finish();

        timestamp_ns = selected_buffer->metadata().timestamp;

        requeue_request(selected);

        return true;
    }
};

camera_capture::camera_capture(const camera_config &config)
    : impl_(std::make_unique<implementation>())
{
    impl_->initialize(config);
}

camera_capture::~camera_capture() = default;

void camera_capture::start() { impl_->start(); }

void camera_capture::stop() { impl_->stop(); }

bool camera_capture::read_frame(AVFrame *frame, std::uint64_t &timestamp_ns,
                                std::chrono::milliseconds timeout)
{
    return impl_->read_frame(frame, timestamp_ns, timeout);
}

} // namespace hush
