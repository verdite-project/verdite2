// The Windows half of window_icon.h's desktop icon. Explorer draws a shortcut with its
// target's own icon, and the program ships none, so the shortcuts are given icon.ico.
#include <kf/platform/window_icon.h>

#include <windows.h>

#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

namespace kf {
namespace {
namespace fs = std::filesystem;
constexpr DWORD most_path_letters = 1024;
using PathLetters = std::array<wchar_t, most_path_letters>;

struct Releaser {
    void operator()(IUnknown *object) const { object->Release(); }
};
template <typename Interface> using Held = std::unique_ptr<Interface, Releaser>;

class ComOnThisThread {
public:
    ComOnThisThread() : ready_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
    ~ComOnThisThread() {
        if (ready_)
            CoUninitialize();
    }
    ComOnThisThread(const ComOnThisThread &) = delete;
    ComOnThisThread &operator=(const ComOnThisThread &) = delete;
    ComOnThisThread(ComOnThisThread &&) = delete;
    ComOnThisThread &operator=(ComOnThisThread &&) = delete;
    [[nodiscard]] bool ready() const { return ready_; }

private:
    bool ready_;
};

bool same_path(const wchar_t *a, const wchar_t *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }

// The program's own path; empty when Windows does not say.
fs::path this_program() {
    PathLetters path{};
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), most_path_letters);
    return length == 0 || length == most_path_letters ? fs::path{} : fs::path(path.data());
}

struct ShortcutFolder {
    fs::path path;
    enum class Depth : u8 { itself, below } depth; // whether its folders are looked in too
};

// Where shortcuts are: main's five.
std::vector<ShortcutFolder> shortcut_folders() {
    using enum ShortcutFolder::Depth;
    struct Known {
        const KNOWNFOLDERID &id;
        const wchar_t *inside;
        ShortcutFolder::Depth depth;
    };
    const std::array<Known, 5> known = {
        {{FOLDERID_Desktop, L"", itself},
         {FOLDERID_PublicDesktop, L"", itself},
         {FOLDERID_Programs, L"", below},
         {FOLDERID_CommonPrograms, L"", below},
         {FOLDERID_RoamingAppData, L"Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar", itself}}};
    std::vector<ShortcutFolder> folders;
    folders.reserve(known.size());
    for (const Known &folder : known) {
        PWSTR found = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(folder.id, KF_FLAG_DEFAULT, nullptr, &found)))
            folders.push_back({fs::path(found) / folder.inside, folder.depth});
        CoTaskMemFree(found);
    }
    return folders;
}

template <typename Walk> void add_shortcuts(std::vector<fs::path> &shortcuts, Walk walk) {
    std::error_code error;
    for (; !error && walk != Walk{}; walk.increment(error))
        if (same_path(walk->path().extension().c_str(), L".lnk"))
            shortcuts.push_back(walk->path());
}

std::vector<fs::path> shortcuts_in(const ShortcutFolder &folder) {
    constexpr auto skip = fs::directory_options::skip_permission_denied;
    std::vector<fs::path> shortcuts;
    std::error_code error;
    if (folder.depth == ShortcutFolder::Depth::below) {
        if (fs::recursive_directory_iterator walk(folder.path, skip, error); !error)
            add_shortcuts(shortcuts, std::move(walk));
    } else if (fs::directory_iterator walk(folder.path, skip, error); !error) {
        add_shortcuts(shortcuts, std::move(walk));
    }
    return shortcuts;
}

enum class Outcome : u8 { left_alone, set, refused };

// Gives the shortcut the icon if it starts the program and does not have it.
Outcome give_icon(const fs::path &shortcut, const fs::path &icon, const fs::path &program) {
    void *made = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, &made)))
        return Outcome::left_alone;
    const Held<IShellLinkW> link(static_cast<IShellLinkW *>(made));
    if (FAILED(link->QueryInterface(IID_IPersistFile, &made)))
        return Outcome::left_alone;
    const Held<IPersistFile> file(static_cast<IPersistFile *>(made));
    PathLetters target{}, worn{};
    int index = 0;
    if (FAILED(file->Load(shortcut.c_str(), STGM_READ)) ||
        FAILED(link->GetPath(target.data(), most_path_letters, nullptr, 0)) ||
        !same_path(target.data(), program.c_str()))
        return Outcome::left_alone;
    if (SUCCEEDED(link->GetIconLocation(worn.data(), most_path_letters, &index)) && index == 0 &&
        same_path(worn.data(), icon.c_str()))
        return Outcome::left_alone;
    const bool saved = SUCCEEDED(link->SetIconLocation(icon.c_str(), 0)) && SUCCEEDED(file->Save(shortcut.c_str(), TRUE));
    return saved ? Outcome::set : Outcome::refused;
}

enum class IconFile : u8 { as_it_was, written, failed };

IconFile write_icon(const fs::path &path, const std::vector<u8> &wanted) {
    {
        std::ifstream there(path, std::ios::binary);
        const std::vector<char> bytes{std::istreambuf_iterator<char>(there), {}};
        if (std::ranges::equal(bytes, wanted, {}, [](char byte) { return static_cast<u8>(byte); }))
            return IconFile::as_it_was;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    std::ranges::copy(wanted, std::ostreambuf_iterator<char>(file));
    file.close();
    return file.fail() ? IconFile::failed : IconFile::written;
}

// On a thread of its own: the Start menu can hold hundreds of shortcuts.
void give_icon_to_shortcuts(const fs::path &icon, IconFile state) {
    const ComOnThisThread com;
    const fs::path program = this_program();
    if (!com.ready() || program.empty())
        return;
    int set = 0;
    for (const ShortcutFolder &folder : shortcut_folders())
        for (const fs::path &shortcut : shortcuts_in(folder))
            switch (give_icon(shortcut, icon, program)) {
            case Outcome::left_alone: break;
            case Outcome::set:
                ++set;
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, shortcut.c_str(), nullptr);
                break;
            case Outcome::refused:
                std::fprintf(stderr, "kf2: the icon: the shortcut %s could not be changed\n", shortcut.string().c_str());
                break;
            }
    // Explorer keeps the picture it had for a path until it is told.
    if (state == IconFile::written)
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (set > 0)
        std::printf("kf2: the icon: %d shortcut(s) now have it\n", set);
}
} // namespace

std::future<void> desktop_icon_publish(const CardIcon &icon, const std::string &user_folder) {
    std::error_code error;
    const fs::path path = fs::absolute(fs::path(user_folder) / "icon.ico", error);
    const IconFile state = error ? IconFile::failed : write_icon(path, windows_icon_file(icon));
    if (state == IconFile::failed) {
        std::fprintf(stderr, "kf2: the icon: %s was not written\n", path.string().c_str());
        return {};
    }
    return std::async(std::launch::async, give_icon_to_shortcuts, path, state);
}
} // namespace kf
