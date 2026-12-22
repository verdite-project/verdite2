#ifndef VERDITE_STATE_STORE_H
#define VERDITE_STATE_STORE_H
// A folder of save states: numbered slots, and a history every save also goes
// into, thinned by verdite/quick_history.h. Files are packed and written on a
// thread of their own, each to a temporary name and then moved over the old
// one, so a crash or a full disk leaves the state that was there. Two label
// fields are read here: "time" (Unix seconds) and "map" (a number).
//
// Called from one thread, the game's.
#include <verdite/state_file.h>

#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace verdite {

inline constexpr int state_slot_count = 10;

struct StatePlace {
    enum class Kind : unsigned char { slot, history };
    Kind kind = Kind::slot;
    int number = 0; // a slot from 0, or a history entry from 1, the newest highest
    bool operator==(const StatePlace &) const = default;
};

class StateStore {
  public:
    explicit StateStore(std::filesystem::path folder);
    ~StateStore(); // waits for the writes
    StateStore(const StateStore &) = delete;
    StateStore &operator=(const StateStore &) = delete;
    StateStore(StateStore &&) = delete;
    StateStore &operator=(StateStore &&) = delete;

    // Queues the state for a slot and the history.
    void save(int slot, StateFile state);
    struct Written {
        int slot;
        std::string problem; // empty when it was written
    };
    // The saves finished since the last call.
    std::vector<Written> take_written();
    // Waits for the writes queued so far.
    void finish();

    // A place's state, checked whole, after any write under way.
    StateFileRead load(StatePlace place);
    // Its label; nothing when the place holds no state.
    std::optional<StateLabel> label(StatePlace place) const;
    std::vector<StatePlace> history() const; // newest first

  private:
    struct Results; // shared with the writing thread, behind a mutex
    std::filesystem::path folder_;
    std::shared_ptr<Results> results_;
    std::shared_future<void> writing_;
};

} // namespace verdite

#endif // VERDITE_STATE_STORE_H
