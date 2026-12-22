#include <kf/platform/settings_file.h>

#include <cJSON.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <vector>

namespace kf {
namespace {
namespace fs = std::filesystem;

struct JsonDeleter {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;
struct TextDeleter {
    void operator()(char *text) const { cJSON_free(text); }
};

std::vector<std::string> path_parts(const std::string &key) {
    std::vector<std::string> parts;
    std::stringstream stream(key);
    for (std::string part; std::getline(stream, part, '.');)
        parts.push_back(part);
    return parts;
}

// The object member named name, or a new empty one in the place of whatever
// else is there. Null when memory ran out.
cJSON *group_in(cJSON *parent, const std::string &name) {
    cJSON *group = cJSON_GetObjectItemCaseSensitive(parent, name.c_str());
    if (cJSON_IsObject(group))
        return group;
    cJSON_DeleteItemFromObjectCaseSensitive(parent, name.c_str());
    return cJSON_AddObjectToObject(parent, name.c_str());
}

bool set_key(cJSON *root, const std::string &key, const std::string &json) {
    Json value(cJSON_Parse(json.c_str()));
    const std::vector<std::string> parts = path_parts(key);
    if (!value || parts.empty())
        return false;
    cJSON *group = root;
    for (std::size_t i = 0; group && i + 1 < parts.size(); ++i)
        group = group_in(group, parts[i]);
    if (!group)
        return false;
    const char *name = parts.back().c_str();
    const bool added = cJSON_GetObjectItemCaseSensitive(group, name)
                           ? cJSON_ReplaceItemInObjectCaseSensitive(group, name, value.get())
                           : cJSON_AddItemToObject(group, name, value.get());
    if (!added)
        return false;
    [[maybe_unused]] const cJSON *in_the_tree = value.release();
    return true;
}

void remove_key(cJSON *root, const std::string &key) {
    const std::vector<std::string> parts = path_parts(key);
    std::vector<cJSON *> groups = {root};
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        cJSON *group = cJSON_GetObjectItemCaseSensitive(groups.back(), parts[i].c_str());
        if (!cJSON_IsObject(group))
            return;
        groups.push_back(group);
    }
    for (std::size_t i = parts.size(); i-- > 0;) {
        cJSON_DeleteItemFromObjectCaseSensitive(groups[i], parts[i].c_str());
        if (groups[i]->child)
            return; // it holds something else
    }
}

bool write_whole(const fs::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    return !file.fail();
}

struct FileText {
    std::string text = "{}";
    std::optional<std::string> problem;
};

FileText read_file(const fs::path &path) {
    std::error_code error;
    if (!fs::exists(path, error))
        return error ? FileText{{}, error.message()} : FileText{};
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    if (file.peek() != std::ifstream::traits_type::eof())
        text << file.rdbuf();
    if (!file.is_open() || file.bad() || text.fail())
        return {{}, "cannot be read"};
    return {text.str(), {}};
}
} // namespace

std::optional<std::string> settings_text_edited(const std::string &text, std::span<const SettingEdit> edits) {
    const Json root(cJSON_Parse(text.c_str()));
    if (!root || !cJSON_IsObject(root.get()))
        return std::nullopt;
    for (const SettingEdit &edit : edits) {
        if (!edit.json)
            remove_key(root.get(), edit.key);
        else if (!set_key(root.get(), edit.key, *edit.json))
            return std::nullopt;
    }
    const std::unique_ptr<char, TextDeleter> printed(cJSON_Print(root.get()));
    if (!printed)
        return std::nullopt;
    return std::string(printed.get()) + "\n";
}

std::optional<std::string> settings_file_edit(const std::string &path, std::span<const SettingEdit> edits) {
    std::error_code error;
    // Through a link, so the rename below replaces the file and not the link.
    fs::path file = fs::weakly_canonical(path, error);
    if (error)
        file = path;
    const FileText old = read_file(file);
    if (old.problem) // left alone: what it holds is not known
        return path + ": " + *old.problem;

    std::optional<std::string> edited = settings_text_edited(old.text, edits);
    if (!edited) {
        fs::path broken = file;
        broken += ".broken";
        fs::copy_file(file, broken, fs::copy_options::overwrite_existing, error);
        if (error)
            return path + ": not a JSON object, and could not be kept aside: " + error.message();
        edited = settings_text_edited("{}", edits);
        if (!edited)
            return path + ": an edit is not JSON";
    }

    fs::path temporary = file;
    temporary += ".tmp";
    if (file.has_parent_path())
        fs::create_directories(file.parent_path(), error);
    if (!write_whole(temporary, *edited)) {
        fs::remove(temporary, error);
        return path + ": cannot be written";
    }
    fs::rename(temporary, file, error);
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return path + ": " + error.message();
    }
    return std::nullopt;
}
} // namespace kf
