#include "rml.h"

#include <verdite/rml_text.h>

namespace kf::rml {
using verdite::rml_escaped;

std::string pressed(std::string_view action, std::string_view value) {
    return " data-action=\"" + rml_escaped(action) + "\" data-value=\"" + rml_escaped(value) + "\"";
}

std::string text(std::string_view tag, std::string_view text, std::string_view classes) {
    const std::string name(tag);
    return "<" + name + (classes.empty() ? "" : " class=\"" + std::string(classes) + "\"") + ">" + rml_escaped(text) +
           "</" + name + ">";
}

std::string button(std::string_view action, std::string_view value, std::string_view label) {
    return "<push" + pressed(action, value) + ">" + rml_escaped(label) + "</push>";
}

std::string button_off(std::string_view label) { return text("push", label, "off"); }
} // namespace kf::rml
