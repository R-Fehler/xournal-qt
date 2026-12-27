/*
 * xournal-qt: whether the pressure changes the width of the pen in hand (qt/input-feel, qt/docs/features/toolbox.md).
 *
 * Upstream has one setting for all tools ("pressureSensitivity"). A pen of the toolbox can have its own choice
 * ("pressure" of its entry); taking the pen keeps it in our settings ("xournalQt" / "penPressure": "on", "off", empty:
 * none), as PenFill.h does with the fill color. Without one the pen follows upstream's setting, as every other tool.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>

#include "control/ToolEnums.h"

class Settings;

namespace xqt::penpressure {

/// The own choice of the pen in hand (none, or another tool than the pen: nullopt)
std::optional<bool> own(Settings& settings, ToolType type);
/// Written only when it changes
void setOwn(Settings& settings, std::optional<bool> on);
/// The pressure of the device changes the width of what this tool draws: its own choice, else the setting
bool changesWidth(Settings& settings, ToolType type);

}  // namespace xqt::penpressure
