#include "batch_thread.h"

#include "light_sets.h"

#include <cstdio>
#include <cstdlib>
#include <system_error>
#include <utility>

namespace kf {
BatchThread::~BatchThread() {
    {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return stage_ != Stage::batching; });
        stage_ = Stage::stopping;
    }
    changed_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

void BatchThread::start(const BatchInput &input) {
    {
        std::scoped_lock lock(mutex_);
        if (stage_ != Stage::idle) {
            std::fprintf(stderr, "[renderer] an update was batched before the last one was taken\n");
            std::abort();
        }
        job_.faces.assign(input.faces.begin(), input.faces.end());
        job_.parts.assign(input.parts.begin(), input.parts.end());
        job_.rules = input.rules;
        job_.texture_changes = input.texture_changes;
        stage_ = Stage::batching;
    }
    if (thread_.joinable()) {
        changed_.notify_all();
        return;
    }
    if (!no_thread_) {
        try {
            thread_ = std::thread(&BatchThread::run, this);
            return;
        } catch (const std::system_error &error) {
            std::fprintf(stderr, "[renderer] batching on the game thread: %s\n", error.what());
            no_thread_ = true;
        }
    }
    // No thread to be had: the update is batched here, done before start returns.
    BatchResult result = batch_job();
    std::scoped_lock lock(mutex_);
    result_ = std::move(result);
    stage_ = Stage::done;
}

bool BatchThread::in_hand() const {
    std::scoped_lock lock(mutex_);
    return stage_ == Stage::batching || stage_ == Stage::done;
}

std::optional<BatchResult> BatchThread::take_if_done() {
    std::scoped_lock lock(mutex_);
    if (stage_ != Stage::done)
        return std::nullopt;
    stage_ = Stage::idle;
    return std::exchange(result_, {});
}

std::optional<BatchResult> BatchThread::finish() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return stage_ != Stage::batching; });
    if (stage_ != Stage::done)
        return std::nullopt;
    stage_ = Stage::idle;
    return std::exchange(result_, {});
}

void BatchThread::run() {
    for (;;) {
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return stage_ == Stage::batching || stage_ == Stage::stopping; });
            if (stage_ == Stage::stopping)
                return;
        }
        BatchResult result = batch_job();
        {
            std::scoped_lock lock(mutex_);
            result_ = std::move(result);
            stage_ = Stage::done;
        }
        changed_.notify_all();
    }
}

// On the batching thread.
BatchResult BatchThread::batch_job() {
    if (job_.texture_changes)
        layers_.invalidate(*job_.texture_changes);
    else
        layers_.invalidate();
    layers_.begin_update();
    BatchResult result;
    result.batch = batch_faces(job_.faces, job_.rules, layers_);
    result.uploads = layers_.take_uploads();
    result.light_set_parts = light_set_parts(job_.rules.light_set_count, job_.faces, job_.parts);
    return result;
}
} // namespace kf
