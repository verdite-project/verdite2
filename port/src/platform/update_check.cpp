#include <kf/platform/update_check.h>

#include "web_page.h"

#include <kf/platform/settings.h>
#include <kf/platform/settings_file.h>

#include <verdite/agent.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

namespace kf {
namespace {
constexpr const char *latest_release = "https://api.github.com/repos/verdite-project/verdite2/releases/latest";

enum class Asking { hourly, now };

class UpdateCheck {
public:
    UpdateCheck(const std::string &folder, std::string version, Asking asking)
        : path_(folder + "update.json"), version_(std::move(version)), asking_(asking), thread_([this] { run(); }) {}
    ~UpdateCheck() {
        stop_ = true;
        thread_.join();
    }
    UpdateCheck(const UpdateCheck &) = delete;
    UpdateCheck &operator=(const UpdateCheck &) = delete;

    std::optional<Release> news() const {
        const std::lock_guard lock(mutex_);
        return news_;
    }
    void skip(const Release &release) {
        const std::lock_guard lock(mutex_);
        news_.reset();
        keep(std::vector<SettingEdit>{{"skipped", verdite::json_quote(release.tag)}});
    }

private:
    void run(); // the check's thread
    std::optional<Release> ask() const;
    UpdateNotes notes() const {
        std::ifstream file(path_, std::ios::binary);
        return read_update_notes(std::string(std::istreambuf_iterator<char>(file), {}));
    }
    void keep(const std::vector<SettingEdit> &edits) const {
        if (const auto problem = settings_file_edit(path_, edits))
            std::fprintf(stderr, "kf2: update.json was not written: %s\n", problem->c_str());
    }

    const std::string path_, version_;
    const Asking asking_;
    std::atomic<bool> stop_ = false;
    mutable std::mutex mutex_; // the file and news_
    std::optional<Release> news_;
    std::thread thread_; // last: it uses the rest
};

void UpdateCheck::run() {
    const std::int64_t now_s =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto due = [&] {
        const std::lock_guard lock(mutex_);
        return asking_ == Asking::now || update_check_due(notes(), now_s);
    };
    // Outside the lock: it can take ten seconds.
    const std::optional<Release> latest = due() ? ask() : std::nullopt;
    const std::lock_guard lock(mutex_);
    if (latest)
        keep({{"checked", std::to_string(now_s)},
              {"tag", verdite::json_quote(latest->tag)},
              {"page", verdite::json_quote(latest->page)}});
    news_ = release_to_announce(notes(), version_);
    if (news_)
        std::printf("kf2: %s is out (this is %s): %s\n", news_->tag.c_str(), version_.c_str(), news_->page.c_str());
}

std::optional<Release> UpdateCheck::ask() const {
    const WebAnswer answer =
        fetch_web_page({latest_release, "application/vnd.github+json", "Verdite2/" + version_}, stop_);
    const auto release = answer.body ? release_in_answer(*answer.body) : std::nullopt;
    if (!release && !stop_)
        std::fprintf(stderr, "kf2: the check for a newer release failed: %s\n",
                     answer.body ? "the answer names none" : answer.problem.c_str());
    return release;
}

std::unique_ptr<UpdateCheck> check;
} // namespace

void update_check_start(const std::string &folder, const std::string &version) {
    const char *asked = std::getenv("KF_UPDATE_CHECK");
    const std::string_view way = asked ? asked : "";
    if (way == "force")
        check = std::make_unique<UpdateCheck>(folder, version, Asking::now);
    else if (way != "0" && settings().interface.update_check && is_a_release(version))
        check = std::make_unique<UpdateCheck>(folder, version, Asking::hourly);
}

void update_check_stop() { check.reset(); }

std::optional<Release> update_check_news() { return check ? check->news() : std::nullopt; }

void update_check_skip(const Release &release) {
    if (check)
        check->skip(release);
}
} // namespace kf
