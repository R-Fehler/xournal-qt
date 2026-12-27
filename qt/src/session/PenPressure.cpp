#include "PenPressure.h"

#include <string>

#include "control/settings/Settings.h"

namespace xqt::penpressure {

namespace {
const char* const CUSTOM = "xournalQt";
const char* const KEY = "penPressure";

std::optional<bool> stored(Settings& settings) {
    std::string text;
    if (!settings.getCustomElement(CUSTOM).getString(KEY, text) || (text != "on" && text != "off")) {
        return std::nullopt;
    }
    return text == "on";
}
}  // namespace

std::optional<bool> own(Settings& settings, ToolType type) {
    return type == TOOL_PEN ? stored(settings) : std::nullopt;
}

void setOwn(Settings& settings, std::optional<bool> on) {
    if (stored(settings) == on) {
        return;
    }
    settings.getCustomElement(CUSTOM).setString(KEY, !on ? "" : *on ? "on" : "off");
    settings.customSettingsChanged();
}

bool changesWidth(Settings& settings, ToolType type) {
    return own(settings, type).value_or(settings.isPressureSensitivity());
}

}  // namespace xqt::penpressure
