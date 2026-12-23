#ifndef KF_PLATFORM_ZIP_ENTRY_H
#define KF_PLATFORM_ZIP_ENTRY_H

// One file out of a zip archive, such as a spreadsheet's content.xml. The
// archive may be anyone's: every offset and size in it is checked.

#include <kf/platform/types.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace kf {
// Nothing when the archive has no such file, it is larger than most_bytes, or
// it is damaged, encrypted or packed in a way other than deflate.
[[nodiscard]] std::optional<std::string> read_zip_entry(std::span<const u8> zip, std::string_view name,
                                                        std::size_t most_bytes);
} // namespace kf

#endif // KF_PLATFORM_ZIP_ENTRY_H
