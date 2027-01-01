#pragma once
// A finished on-screen prompt, independent of RecompFrontend, so a view can be
// laid out and tested without a controller. docs/controllers.md.
#include <string>
#include <vector>

#include <RmlUi/Core/StringUtilities.h>

namespace lambo::ui {

struct PromptPart {
    std::string glyph;  // PromptFont characters, empty when the part is plain text
    bool prompt_font = true;
    std::string name;   // plain-language fallback ("Left Shift", "L2", "Not set")
};

struct Prompt {
    std::vector<PromptPart> parts;
};

struct ShowroomPrompts {
    Prompt look, close_up, rev, back;
};

struct QuickRacePrompts {
    Prompt choose, start, back;
};

struct PitPrompts {
    Prompt fuel, tires;
};

inline std::string prompt_html(const Prompt& prompt) {
    std::string html;
    for (const PromptPart& part : prompt.parts) {
        const bool has_glyph = !part.glyph.empty();
        html += has_glyph ? "<span class=\"prompt-glyph\">" : "<span class=\"prompt-name\">";
        html += Rml::StringUtilities::EncodeRml(has_glyph ? part.glyph : part.name);
        html += "</span>";
    }
    return html;
}

inline std::string prompt_plain(const Prompt& prompt) {
    std::string text;
    for (const PromptPart& part : prompt.parts) {
        if (!text.empty()) text += " / ";
        text += part.name;
    }
    return text;
}

inline Prompt prompt_from_name(const std::string& name) {
    return Prompt{{PromptPart{"", false, name}}};
}

} // namespace lambo::ui
