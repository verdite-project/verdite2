// Unit tests for opening and checking a disc image (port/src/runtime/runtime.h) and for choosing one
// (port/include/kf/platform/disc_choice.h). The images are made here: their file names, no game data.
#include "runtime.h"

#include <kf/platform/disc_choice.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace kf;
namespace fs = std::filesystem;

namespace {
int failures = 0;

void expect(bool condition, const std::string &what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
}

constexpr std::size_t sector_bytes = 2048;
constexpr u32 root_lba = 20, cd_lba = 21, com_lba = 22, op_lba = 23, cnf_lba = 24, first_file_lba = 25;

void put_le32(std::string &image, std::size_t at, u32 value) {
    for (int i = 0; i < 4; ++i)
        image[at + static_cast<std::size_t>(i)] = static_cast<char>(value >> (8 * i));
}

// Directory records one after another in one sector.
class Directory {
public:
    Directory(std::string &image, u32 lba) : image_(image), at_(lba * sector_bytes) {}
    void add(std::string_view name, u32 lba, u32 size, bool folder) {
        const std::size_t length = (33 + name.size() + 1) & ~std::size_t{1};
        image_[at_] = static_cast<char>(length);
        put_le32(image_, at_ + 2, lba);
        put_le32(image_, at_ + 10, size);
        image_[at_ + 25] = folder ? 2 : 0;
        image_[at_ + 32] = static_cast<char>(name.size());
        std::ranges::copy(name, image_.begin() + static_cast<std::ptrdiff_t>(at_ + 33));
        at_ += length;
    }

private:
    std::string &image_;
    std::size_t at_;
};

// A 2048-byte-sector image of a disc that boots boot, with the files the port reads, a sector each.
std::string disc_image(const std::string &boot) {
    const std::vector<std::string> com = {"FDAT.T", "ITEM.T", "MO.T", "RTIM.T", "RTMD.T", "TALK.T", "VAB.T"};
    const std::vector<std::string> op = {"OP.D", "OP0.S", "OP1.S", "OP2.S", "ED0.S", "ED1.S"};
    std::string image((first_file_lba + com.size() + op.size()) * sector_bytes, '\0');
    image.replace(16 * sector_bytes, 6, "\1CD001");
    put_le32(image, 16 * sector_bytes + 158, root_lba);
    put_le32(image, 16 * sector_bytes + 166, sector_bytes);
    const std::string cnf = "BOOT = cdrom:\\" + boot + ";1\r\n";
    image.replace(cnf_lba * sector_bytes, cnf.size(), cnf);
    Directory root(image, root_lba);
    root.add("CD", cd_lba, sector_bytes, true);
    root.add("OP", op_lba, sector_bytes, true);
    root.add("SYSTEM.CNF;1", cnf_lba, static_cast<u32>(cnf.size()), false);
    Directory(image, cd_lba).add("COM", com_lba, sector_bytes, true);
    u32 lba = first_file_lba;
    Directory com_folder(image, com_lba), op_folder(image, op_lba);
    for (const std::string &name : com)
        com_folder.add(name + ";1", lba++, sector_bytes, false);
    for (const std::string &name : op)
        op_folder.add(name + ";1", lba++, sector_bytes, false);
    return image;
}

struct Scratch {
    fs::path root = fs::temp_directory_path() / ("kf2-disc-" + std::to_string(std::random_device{}()));
    Scratch() { fs::create_directories(root); }
    ~Scratch() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    Scratch(const Scratch &) = delete;
    Scratch &operator=(const Scratch &) = delete;
    std::string file(const char *name, const std::string &bytes) const {
        const std::string path = (root / name).string();
        std::ofstream(path, std::ios::binary) << bytes;
        return path;
    }
};

bool refused_saying(const std::string &path, const std::string &words) {
    const auto problem = psx::disc_open(path);
    if (problem && problem->find(words) != std::string::npos)
        return true;
    std::printf("  said: %s\n", problem ? problem->c_str() : "(opened)");
    return false;
}

void checks_the_disc(const Scratch &scratch) {
    const std::string good = disc_image("SLUS_001.58");
    const std::string iso = scratch.file("good.iso", good);
    expect(!psx::disc_open(iso), "King's Field opens");
    u32 lba = 0, size = 0;
    expect(psx::disc_find("cdrom:\\CD\\COM\\FDAT.T;1", &lba, &size) && lba == first_file_lba, "a file is found");
    std::vector<u8> sector(sector_bytes);
    expect(!psx::disc_read_sector(10000, sector.data()), "no read past the end");

    scratch.file("track.bin", good);
    expect(!psx::disc_open(scratch.file("good.CUE", "FILE \"track.bin\" BINARY\n")), "a cue names its bin");
    expect(refused_saying(scratch.file("lost.cue", "FILE \"gone.bin\" BINARY\n"), "gone.bin"), "a missing bin is named");
    expect(refused_saying(scratch.file("out.cue", "FILE \"../track.bin\" BINARY\n"), "CUE sheet"), "a bin elsewhere");

    expect(refused_saying(scratch.file("kf2.iso", disc_image("SLUS_002.55")), "a different game"), "King's Field II");
    expect(refused_saying(scratch.file("jp.iso", disc_image("SLPS_000.69")), "Japanese"), "the Japanese disc");
    expect(refused_saying(scratch.file("other.iso", disc_image("SCUS_941.63")), "This one is SCUS-94163"), "any other");
    expect(refused_saying(scratch.file("short.iso", good.substr(0, good.size() - sector_bytes)), "cut short"),
           "a short dump");
    expect(refused_saying(scratch.file("text.bin", "a text file, not a disc"), "not a disc image"), "not an image");
    expect(refused_saying(scratch.file("game.chd", "MComprHD"), ".chd"), "a CHD is named as such");
    expect(refused_saying((scratch.root / "none.iso").string(), "Cannot open"), "no such file");
    expect(!psx::disc_find("SYSTEM.CNF", &lba, &size), "a refused disc is not left open");
}

// Directory records that lie about their lengths, as a damaged image may.
void survives_a_damaged_directory(const Scratch &scratch) {
    std::string image = disc_image("SLUS_001.58");
    for (const int length : {1, 32, 33, 200, 255}) {
        image[root_lba * sector_bytes] = static_cast<char>(length);
        image[root_lba * sector_bytes + 32] = static_cast<char>(255);
        expect(psx::disc_open(scratch.file("damaged.iso", image)).has_value(), "a damaged directory is refused");
    }
}

void asks_until_one_opens() {
    std::vector<std::string> asked;
    std::vector<std::string> answers = {"bad.iso", "good.iso"};
    const DiscChooser chooser{
        [](const std::string &path) -> std::optional<std::string> {
            return path == "good.iso" ? std::nullopt : std::optional("no " + path);
        },
        [&](const std::string &problem) -> std::optional<std::string> {
            asked.push_back(problem);
            if (answers.empty())
                return std::nullopt;
            std::string answer = answers.front();
            answers.erase(answers.begin());
            return answer;
        }};
    auto chosen = choose_disc("good.iso", chooser);
    expect(chosen && !chosen->asked && asked.empty(), "a remembered disc is played without asking");
    chosen = choose_disc("", chooser);
    expect(chosen && chosen->asked && chosen->path == "good.iso", "asked again after a wrong one");
    expect(asked == std::vector<std::string>{"", "no bad.iso"}, "and told why");
    asked.clear();
    expect(!choose_disc("moved.iso", chooser) && asked == std::vector<std::string>{"no moved.iso"},
           "a remembered disc that is gone is asked about; quitting plays nothing");
}
} // namespace

int main() {
    const Scratch scratch;
    checks_the_disc(scratch);
    survives_a_damaged_directory(scratch);
    asks_until_one_opens();
    if (failures == 0)
        std::printf("disc: all passed\n");
    return failures == 0 ? 0 : 1;
}
