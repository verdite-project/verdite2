#include "desktop_dialog.h"

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <memory>
#include <mutex>
#include <vector>

namespace kf {
namespace {
constexpr Uint32 poll_ms = 10;

// SDL's video while a box or a dialog is up.
class DesktopSession {
public:
    DesktopSession() : started_(SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        if (!started_)
            std::fprintf(stderr, "kf2: no desktop to ask on: %s\n", SDL_GetError());
    }
    ~DesktopSession() {
        if (started_)
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    DesktopSession(const DesktopSession &) = delete;
    DesktopSession &operator=(const DesktopSession &) = delete;
    [[nodiscard]] bool started() const { return started_; }

private:
    bool started_;
};

// What the file dialog answers with, on whichever thread SDL calls it from. It
// is shared with the callback, which may come after nobody waits any more.
struct DialogAnswer {
    std::mutex mutex;
    bool done = false;
    std::string path;  // empty: closed without a choice
    std::string error; // the dialog could not be shown
};

// On SDL's thread, or this one.
void SDLCALL take_answer(void *held, const char *const *files, int) {
    const std::unique_ptr<std::shared_ptr<DialogAnswer>> answer(static_cast<std::shared_ptr<DialogAnswer> *>(held));
    const std::scoped_lock lock((*answer)->mutex);
    if (!files)
        (*answer)->error = SDL_GetError();
    else if (files[0])
        (*answer)->path = files[0];
    (*answer)->done = true;
}

bool answered(DialogAnswer &answer) {
    const std::scoped_lock lock(answer.mutex);
    return answer.done;
}
} // namespace

std::optional<std::size_t> ask_in_box(const std::string &question, std::span<const char *const> answers) {
    const DesktopSession session;
    if (!session.started() || answers.empty())
        return std::nullopt;
    const std::size_t last = answers.size() - 1;
    // SDL lays the buttons out from the last to the first.
    std::vector<SDL_MessageBoxButtonData> buttons;
    buttons.reserve(answers.size());
    for (std::size_t at = answers.size(); at-- > 0;) {
        const SDL_MessageBoxButtonFlags keys = at == last ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT
                                               : at == 0  ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT
                                                          : 0;
        buttons.push_back({keys, static_cast<int>(at), answers[at]});
    }
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION,       nullptr,        "Verdite2", question.c_str(),
                                 static_cast<int>(buttons.size()), buttons.data(), nullptr};
    int pressed = -1; // closed
    if (!SDL_ShowMessageBox(&box, &pressed)) {
        std::fprintf(stderr, "kf2: no message box: %s\n", SDL_GetError());
        return std::nullopt;
    }
    const auto answer = static_cast<std::size_t>(pressed);
    return pressed >= 0 && answer < answers.size() ? answer : last;
}

std::optional<std::string> pick_disc_image() {
    static constexpr std::array<SDL_DialogFileFilter, 2> filters = {
        {{"Disc images", "cue;bin;iso;chd"}, {"All files", "*"}}};
    const DesktopSession session;
    if (!session.started())
        return std::nullopt;
    const auto answer = std::make_shared<DialogAnswer>();
    // take_answer owns this one, and is always called.
    auto held = std::make_unique<std::shared_ptr<DialogAnswer>>(answer);
    SDL_ShowOpenFileDialog(take_answer, held.release(), nullptr, filters.data(), static_cast<int>(filters.size()),
                           nullptr, false);
    while (!answered(*answer)) {
        SDL_PumpEvents(); // the dialog's answer comes through the event loop
        SDL_Delay(poll_ms);
    }
    const std::scoped_lock lock(answer->mutex);
    if (answer->error.empty())
        return answer->path;
    std::fprintf(stderr, "kf2: no file dialog: %s\n", answer->error.c_str());
    return std::nullopt;
}

std::optional<std::string> ask_for_image(const ImageQuestion &question) {
    const std::array<const char *, 2> buttons = {question.pick, question.leave};
    for (;;) {
        const auto pressed = ask_in_box(question.text, buttons);
        if (pressed && *pressed != 0)
            return std::nullopt;
        auto path = pick_disc_image(); // where there is no box, the dialog alone
        if (!path)
            return std::nullopt;
        if (!path->empty())
            return path;
        if (!pressed)
            return std::nullopt;
    }
}
} // namespace kf
