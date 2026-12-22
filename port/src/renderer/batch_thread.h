#ifndef KF_RENDERER_BATCH_THREAD_H
#define KF_RENDERER_BATCH_THREAD_H
// Batches game updates (batch_faces) on a thread of its own, one at a time,
// so the frames shown between updates keep their rhythm while a long draw
// distance's faces are sorted and packed. Owns the texture layers: only its
// thread assigns them, and each result lists the layers to upload. Knows no
// graphics API.
#include <kf/renderer/backend.h>

#include "frame_batch.h"
#include "texture_layers.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

namespace kf {
// One update to batch. Copied by start, so the game can build the next one meanwhile.
struct BatchInput {
    std::span<const DrawFace> faces;
    std::span<const PartMove> parts;      // GameFrame::parts, for light_set_parts
    BatchRules rules;
    // What changed in video memory since the last update; none: decode every layer again.
    std::optional<std::vector<TextureArea>> texture_changes;
};

struct BatchResult {
    FrameBatch batch;
    std::vector<LayerUpload> uploads;     // layers assigned by this update, to decode and upload
    std::vector<u16> light_set_parts;     // light_set_parts of the update
};

class BatchThread {
public:
    BatchThread() = default;
    ~BatchThread();                       // waits for the update in hand
    BatchThread(const BatchThread &) = delete;
    BatchThread &operator=(const BatchThread &) = delete;

    // Starts batching an update. Nothing may be in hand: take the last result first.
    void start(const BatchInput &input);
    // Whether an update was started and its result not yet taken.
    bool in_hand() const;
    // The result once batched; none while batching, or with nothing in hand.
    std::optional<BatchResult> take_if_done();
    // Waits for the update in hand and returns its result; none with nothing in hand.
    std::optional<BatchResult> finish();

private:
    enum class Stage { idle, batching, done, stopping };
    struct Job {
        std::vector<DrawFace> faces;      // kept between updates, so their room is reused
        std::vector<PartMove> parts;
        BatchRules rules;
        std::optional<std::vector<TextureArea>> texture_changes;
    };
    // On the batching thread: batches each update handed in, until stopping.
    void run();
    BatchResult batch_job();

    std::thread thread_;                  // started with the first update
    bool no_thread_ = false;              // it could not be started: updates are batched in start
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    Stage stage_ = Stage::idle;           // under mutex_
    // The stage says whose these are: the caller's to fill while idle, the
    // batching thread's while batching, the caller's to take once done.
    Job job_;
    BatchResult result_;
    TextureLayers layers_;                // batch_job's only
};
} // namespace kf

#endif // KF_RENDERER_BATCH_THREAD_H
