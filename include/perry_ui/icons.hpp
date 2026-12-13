#pragma once

#include <QColor>
#include <QIcon>

namespace perry::ui {

enum class IconKind {
    Home,
    Extensions,
    Settings,
    Mouse,
    Keyboard,
    Gamepad,
    Headset,
    Peripheral,
    Controls,
    Lighting,
    Performance,
    Macro,
    Device,
    Apply,
    Sync,
    DryRun,
    Record,
    Reset,
    Add,
    Delete,
    Duplicate,
    Import,
    Export,
    Backup,
    Logs,
    Update,
    Github,
    Palette,
    Tune,
    ChevronDown,
    ChevronLeft,
    ChevronRight,
    ArrowLeft,
    Repeat,
    Wired,
    Wireless,
    Battery,
    Offline,
    Check,
};

QIcon make_icon(IconKind kind, const QColor& color = QColor("#DCE6F5"), int size = 18);

}  // namespace perry::ui
