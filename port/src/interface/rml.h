#ifndef KF_INTERFACE_RML_H
#define KF_INTERFACE_RML_H

// Small pieces of RML the windows build their documents' changing parts from.

#include <string>
#include <string_view>

namespace kf::rml {
// data-action="name" data-value="value", as an element's attributes.
std::string pressed(std::string_view action, std::string_view value);
std::string text(std::string_view tag, std::string_view text, std::string_view classes = {});
std::string button(std::string_view action, std::string_view value, std::string_view label);
std::string button_off(std::string_view label); // drawn dark, does nothing
} // namespace kf::rml

#endif // KF_INTERFACE_RML_H
