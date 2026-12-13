#pragma once

#include <QColor>
#include <QIcon>

namespace phantom_air::gui {

enum class IconKind {
    Mouse,
    Lighting,
    Dpi,
    Macro,
    Device,
    Apply,
    Preview,
    Sync,
    DryRun,
    Record,
    Reset,
    Add,
    Delete,
    Palette,
    Tune,
    ChevronDown,
    ChevronLeft,
    ChevronRight,
    ArrowLeftRight,
    Repeat,
    Sparkles,
    Click,
    Wired,
    Wireless,
    PresetDesktop,
    PresetFps,
    PresetMoba,
    PresetWork,
    PresetHighDpi,
    PresetBaseline,
};

QIcon make_icon(IconKind kind, const QColor& color = QColor("#DCE6F5"), int size = 18);

}  // namespace phantom_air::gui
