#include "picture_writer.h"

#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_thread.h>

#include <cstdio>
#include <memory>
#include <utility>

namespace kf {
namespace {
constexpr std::size_t most_waiting = 4;

struct SurfaceFree {
    void operator()(SDL_Surface *surface) const { SDL_DestroySurface(surface); }
};

// Why it could not be written, or nothing.
std::string write_png(const std::filesystem::path &path, Image &picture) {
    for (std::size_t alpha = 3; alpha < picture.rgba.size(); alpha += 4) // the window's is anything
        picture.rgba[alpha] = 255;
    const std::unique_ptr<SDL_Surface, SurfaceFree> surface(
        SDL_CreateSurfaceFrom(static_cast<int>(picture.width), static_cast<int>(picture.height), SDL_PIXELFORMAT_RGBA32,
                              picture.rgba.data(), static_cast<int>(picture.width * 4)));
    if (!surface || !SDL_SavePNG(surface.get(), path.string().c_str()))
        return path.filename().string() + ": " + SDL_GetError();
    return "";
}

std::string write_text(const std::filesystem::path &path, const std::string &text) {
    std::FILE *file = std::fopen(path.string().c_str(), "w");
    if (!file)
        return path.filename().string() + " could not be made";
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && written ? "" : path.filename().string() + " could not be written";
}
} // namespace

PictureWriter::PictureWriter(std::filesystem::path folder) : folder_(std::move(folder)), thread_([this] { run(); }) {}

PictureWriter::~PictureWriter() {
    {
        const std::scoped_lock lock(mutex_);
        finishing_ = true;
    }
    changed_.notify_one();
    thread_.join();
}

bool PictureWriter::has_room() const {
    const std::scoped_lock lock(mutex_);
    return waiting_.size() < most_waiting;
}

void PictureWriter::add(std::string file_name, Image picture) {
    {
        const std::scoped_lock lock(mutex_);
        waiting_.push_back({std::move(file_name), std::move(picture)});
    }
    changed_.notify_one();
}

void PictureWriter::finish(std::string notes) {
    {
        const std::scoped_lock lock(mutex_);
        notes_ = std::move(notes);
        finishing_ = true;
    }
    changed_.notify_one();
}

std::optional<PictureWriter::Result> PictureWriter::result() const {
    const std::scoped_lock lock(mutex_);
    return done_ ? std::optional(so_far_) : std::nullopt;
}

// On the writer's thread, as is what it calls.
void PictureWriter::run() {
    std::unique_lock lock(mutex_);
    while (write_next(lock)) {
    }
    done_ = true;
    lock.unlock();
    SDL_CleanupTLS(); // SDL's errors keep a text for each thread, and this one is not SDL's
}

bool PictureWriter::write_next(std::unique_lock<std::mutex> &lock) {
    changed_.wait(lock, [this] { return !waiting_.empty() || finishing_; });
    if (!waiting_.empty()) {
        Job job = std::move(waiting_.front());
        waiting_.pop_front();
        if (!so_far_.problem.empty())
            return true; // the rest is let go
        lock.unlock();
        std::string problem = write_png(folder_ / job.file_name, job.picture);
        lock.lock();
        so_far_.pictures += problem.empty() ? 1 : 0;
        so_far_.problem = std::move(problem);
        return true;
    }
    if (const auto notes = std::exchange(notes_, std::nullopt)) {
        lock.unlock();
        std::string problem = write_text(folder_ / "pictures.txt", *notes);
        lock.lock();
        if (so_far_.problem.empty())
            so_far_.problem = std::move(problem);
    }
    return false;
}
} // namespace kf
