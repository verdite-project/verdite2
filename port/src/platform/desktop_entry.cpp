#include <kf/platform/window_icon.h>

namespace kf {
std::string desktop_entry_text(std::string_view path) {
    // The Desktop Entry Specification's Exec: the argument in double quotes with
    // these behind a backslash, % doubled, and then the backslashes doubled
    // again, as in any of the file's strings.
    std::string quoted;
    for (const char c : path) {
        if (c == '%')
            quoted += "%%";
        else if (c == '\\')
            quoted += "\\\\\\\\";
        else if (c == '"' || c == '`' || c == '$')
            quoted.append("\\\\").push_back(c);
        else if (static_cast<unsigned char>(c) >= ' ') // a line break would end the key
            quoted.push_back(c);
    }
    return "[Desktop Entry]\n"
           "Type=Application\n"
           "Name=Verdite2\n"
           "GenericName=King's Field\n"
           "Comment=A PC port of King's Field (SLUS-00158). Requires your own disc image.\n"
           "Exec=\"" +
           quoted +
           "\" %f\n"
           "Icon=verdite2\n"
           "Terminal=false\n"
           "Categories=Game;AdventureGame;\n";
}
} // namespace kf
