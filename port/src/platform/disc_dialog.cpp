#include <kf/platform/disc_choice.h>

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <memory>
#include <mutex>

namespace kf {
namespace {
constexpr const char *box_title = "Verdite2";
constexpr const char *first_question =
    "Choose your disc\n\nVerdite2 plays King's Field (SLUS-00158) from your own copy. "
    "Choose its disc image: a .cue, .bin, .iso or .chd.";
constexpr Uint32 poll_ms = 10;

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

// The file the player picked; "" when they closed the dialog. Nothing when no
// dialog could be shown.
std::optional<std::string> pick_file() {
    static constexpr std::array<SDL_DialogFileFilter, 2> filters = {
        {{"Disc images", "cue;bin;iso;chd"}, {"All files", "*"}}};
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

enum class Reply { choose, quit, no_box };

Reply ask_to_choose(const std::string &text) {
    constexpr int quit_id = 0, choose_id = 1;
    static constexpr std::array<SDL_MessageBoxButtonData, 2> buttons = {
        {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, quit_id, "Quit"},
         {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, choose_id, "Choose disc..."}}};
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION,       nullptr,        box_title, text.c_str(),
                                 static_cast<int>(buttons.size()), buttons.data(), nullptr};
    int pressed = quit_id;
    if (!SDL_ShowMessageBox(&box, &pressed)) {
        std::fprintf(stderr, "kf2: no message box: %s\n", SDL_GetError());
        return Reply::no_box;
    }
    return pressed == choose_id ? Reply::choose : Reply::quit;
}
} // namespace

std::optional<std::string> ask_for_disc(const std::string &problem) {
    if (!problem.empty())
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "kf2: cannot ask for a disc (%s): name one with --disc\n", SDL_GetError());
        return std::nullopt;
    }
    const std::string text = problem.empty() ? first_question : problem + "\n\nChoose another disc image.";
    std::optional<std::string> path;
    // A closed file dialog goes back to the question, where Quit is.
    for (Reply reply = ask_to_choose(text); reply != Reply::quit; reply = ask_to_choose(text)) {
        path = pick_file();
        if (!path)
            std::fprintf(stderr, "kf2: cannot ask for a disc: name one with --disc\n");
        if (!path || !path->empty() || reply == Reply::no_box)
            break;
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return path && !path->empty() ? path : std::nullopt;
}

void tell_start_problem(const std::string &problem) {
    std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, box_title, problem.c_str(), nullptr))
        std::fprintf(stderr, "kf2: no message box: %s\n", SDL_GetError());
}
} // namespace kf
