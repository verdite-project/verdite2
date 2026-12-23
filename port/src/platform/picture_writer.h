#ifndef KF_PLATFORM_PICTURE_WRITER_H
#define KF_PLATFORM_PICTURE_WRITER_H

// Writes pictures into a folder as PNGs on a thread of its own, then the notes
// that go with them. The first problem ends it. Called from one thread.

#include <kf/renderer/frontend.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace kf {
class PictureWriter {
public:
    explicit PictureWriter(std::filesystem::path folder); // which is there
    ~PictureWriter(); // waits for what was added
    PictureWriter(const PictureWriter &) = delete;
    PictureWriter &operator=(const PictureWriter &) = delete;

    // Whether to add another yet: a few wait at most, as each is megabytes.
    bool has_room() const;
    void add(std::string file_name, Image picture);
    // No more pictures: the notes are written last, into pictures.txt.
    void finish(std::string notes);

    struct Result {
        std::size_t pictures = 0;
        std::string problem; // empty when all was written
    };
    std::optional<Result> result() const; // once it is done

private:
    struct Job {
        std::string file_name;
        Image picture;
    };
    void run();
    bool write_next(std::unique_lock<std::mutex> &lock); // false: it is done

    const std::filesystem::path folder_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    // Behind mutex_:
    std::deque<Job> waiting_;
    std::optional<std::string> notes_;
    Result so_far_;
    bool finishing_ = false, done_ = false;

    std::thread thread_; // last: it starts once the rest is there
};
} // namespace kf

#endif // KF_PLATFORM_PICTURE_WRITER_H
