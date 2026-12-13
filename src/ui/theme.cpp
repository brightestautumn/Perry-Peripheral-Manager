#include "perry_ui/theme.hpp"

#include <QApplication>
#include <QPalette>

namespace perry::ui {

namespace {

AppTheme g_theme = AppTheme::MidnightBlue;
UiDensity g_density = UiDensity::Comfortable;

const DynamicPalette kBluePalette = {
    QColor("#0F0E12"), QColor("#17161B"), QColor("#1E1D23"), QColor("#27252E"),
    QColor("#32303B"), QColor("#45424F"),
    QColor("#A8C7FA"), QColor("#062E6F"), QColor("#283956"), QColor("#D3E3FD"),
    QColor("#EAE7EE"), QColor("#A6A1AF"),
    QColor("#281719"), QColor("#4B1F24"), QColor("#F2B8B5"), QColor("#7CE2B2"),
};

const DynamicPalette kCrimsonPalette = {
    QColor("#110D0F"), QColor("#191316"), QColor("#211A1E"), QColor("#2B2227"),
    QColor("#372C32"), QColor("#4E3E47"),
    QColor("#FFB4AB"), QColor("#5F0E15"), QColor("#562228"), QColor("#FFDAD6"),
    QColor("#F2E8EA"), QColor("#B9A2A8"),
    QColor("#291316"), QColor("#4B1A20"), QColor("#FF8A80"), QColor("#7CE2B2"),
};

const DynamicPalette kAmberPalette = {
    QColor("#100E0B"), QColor("#181611"), QColor("#201D17"), QColor("#2B271F"),
    QColor("#363128"), QColor("#4C4639"),
    QColor("#ECCB78"), QColor("#2D2202"), QColor("#473A1E"), QColor("#FDECB4"),
    QColor("#EEEBE5"), QColor("#ABA59A"),
    QColor("#241718"), QColor("#411D21"), QColor("#F2B8B5"), QColor("#81C784"),
};

const DynamicPalette kEmeraldPalette = {
    QColor("#0C100E"), QColor("#131A17"), QColor("#1A231F"), QColor("#222E29"),
    QColor("#2C3B34"), QColor("#40524A"),
    QColor("#80E5B8"), QColor("#043824"), QColor("#1B4936"), QColor("#C6F6DF"),
    QColor("#E6EFEA"), QColor("#9BB0A6"),
    QColor("#231619"), QColor("#3E1C21"), QColor("#F2B8B5"), QColor("#7CE2B2"),
};

const DynamicPalette kVioletPalette = {
    QColor("#100E15"), QColor("#17151E"), QColor("#201D29"), QColor("#292534"),
    QColor("#353042"), QColor("#4A445C"),
    QColor("#D0BCFF"), QColor("#381E72"), QColor("#4B3B76"), QColor("#EADDFF"),
    QColor("#EDE9F4"), QColor("#AAA2BA"),
    QColor("#25161B"), QColor("#411C26"), QColor("#F2B8B5"), QColor("#7CE2B2"),
};

const DynamicPalette kMonoPalette = {
    QColor("#0E0E10"), QColor("#151619"), QColor("#1D1E22"), QColor("#26282E"),
    QColor("#31333B"), QColor("#464954"),
    QColor("#E2E4E9"), QColor("#16181D"), QColor("#333640"), QColor("#F4F6FA"),
    QColor("#ECEDF0"), QColor("#A2A6B0"),
    QColor("#231619"), QColor("#3E1C21"), QColor("#F2B8B5"), QColor("#9EE2C0"),
};

}  // namespace

AppTheme app_theme_from_string(std::string_view s) {
    if (s == "crimson") return AppTheme::CrimsonRose;
    if (s == "amber") return AppTheme::AmberGold;
    if (s == "emerald") return AppTheme::EmeraldTeal;
    if (s == "violet") return AppTheme::VioletAmethyst;
    if (s == "mono") return AppTheme::Monochrome;
    return AppTheme::MidnightBlue;
}

std::string_view to_string(AppTheme theme) {
    switch (theme) {
        case AppTheme::MidnightBlue: return "blue";
        case AppTheme::CrimsonRose: return "crimson";
        case AppTheme::AmberGold: return "amber";
        case AppTheme::EmeraldTeal: return "emerald";
        case AppTheme::VioletAmethyst: return "violet";
        case AppTheme::Monochrome: return "mono";
    }
    return "blue";
}

QString app_theme_label(AppTheme theme) {
    switch (theme) {
        case AppTheme::MidnightBlue: return "Midnight Blue";
        case AppTheme::CrimsonRose: return "Crimson Rose";
        case AppTheme::AmberGold: return "Amber Gold";
        case AppTheme::EmeraldTeal: return "Emerald Teal";
        case AppTheme::VioletAmethyst: return "Violet Amethyst";
        case AppTheme::Monochrome: return "Monochrome";
    }
    return "Midnight Blue";
}

const std::array<AppTheme, 6>& all_app_themes() {
    static const std::array<AppTheme, 6> kThemes = {
        AppTheme::MidnightBlue, AppTheme::CrimsonRose, AppTheme::AmberGold,
        AppTheme::EmeraldTeal,  AppTheme::VioletAmethyst, AppTheme::Monochrome,
    };
    return kThemes;
}

const DynamicPalette& dynamic_palette_for(AppTheme theme) {
    switch (theme) {
        case AppTheme::MidnightBlue: return kBluePalette;
        case AppTheme::CrimsonRose: return kCrimsonPalette;
        case AppTheme::AmberGold: return kAmberPalette;
        case AppTheme::EmeraldTeal: return kEmeraldPalette;
        case AppTheme::VioletAmethyst: return kVioletPalette;
        case AppTheme::Monochrome: return kMonoPalette;
    }
    return kBluePalette;
}

const DynamicPalette& current_dynamic_palette() {
    return dynamic_palette_for(g_theme);
}

AppTheme current_app_theme() {
    return g_theme;
}

UiDensity current_ui_density() {
    return g_density;
}

QString build_m3_stylesheet(const DynamicPalette& p, UiDensity density) {
    const bool compact = (density == UiDensity::Compact);
    const QString pad_btn = compact ? "6px 12px" : "8px 15px";
    const QString pad_pill = compact ? "5px 11px" : "6px 13px";
    const QString pad_inp = compact ? "6px 10px" : "8px 12px";

    return QString(R"QSS(
QMainWindow, QDialog {
    background-color: %1;
    color: %11;
}

QWidget {
    color: %11;
    font-family: "Inter", "Google Sans", "Noto Sans", "DejaVu Sans", sans-serif;
    font-size: 13px;
}

QFrame#NavPill {
    background-color: %2;
    border: none;
    border-radius: 0px;
}

QFrame#M3Sheet {
    background-color: %3;
    border: none;
    border-radius: 20px;
}

QFrame#M3SubSheet {
    background-color: %4;
    border: none;
    border-radius: 14px;
}

QFrame#M3SettingGroup {
    background-color: %4;
    border: none;
    border-radius: 16px;
}

QFrame#M3DeviceStage {
    background-color: %2;
    border: none;
    border-radius: 22px;
}

QFrame#M3DangerSheet {
    background-color: %13;
    border: none;
    border-radius: 20px;
}

QFrame#SnackbarPill {
    background-color: %5;
    border: none;
    border-radius: 16px;
}

QWidget#DropdownPopupHost {
    background-color: transparent;
}

QFrame#DropdownPopupInner {
    background-color: %5;
    border: none;
    border-radius: 16px;
}

QFrame#M3DialogCard {
    background-color: %3;
    border: none;
    border-radius: 22px;
}

QLabel#PageTitle {
    font-size: 18px;
    font-weight: 700;
    color: %11;
}

QLabel#SectionTitle {
    font-size: 14px;
    font-weight: 700;
    color: %11;
}

QLabel#SubHeading {
    font-size: 12px;
    font-weight: 600;
    color: %10;
}

QLabel#Caption, QLabel#SubTitle {
    font-size: 12px;
    color: %12;
}

QLabel#StatusPill {
    background-color: %4;
    border: none;
    border-radius: 14px;
    padding: 6px 13px;
    font-size: 12px;
    font-weight: 600;
}

QLabel#StatusBadgeOk {
    background-color: %9;
    color: %10;
    border: none;
    border-radius: 12px;
    padding: 4px 10px;
    font-size: 11px;
    font-weight: 600;
}

QLabel#StatusBadgeWarn {
    background-color: %14;
    color: %15;
    border: none;
    border-radius: 12px;
    padding: 4px 10px;
    font-size: 11px;
    font-weight: 600;
}

QPushButton {
    background-color: %4;
    color: %11;
    border: none;
    border-radius: 16px;
    padding: )QSS" + pad_btn + R"QSS(;
    font-weight: 600;
}
QPushButton:hover { background-color: %5; }
QPushButton:pressed { background-color: %9; color: %10; }
QPushButton:disabled { background-color: %2; color: %12; }

QPushButton#PrimaryBtn {
    background-color: %7;
    color: %8;
    border: none;
    border-radius: 18px;
}
QPushButton#PrimaryBtn:hover { background-color: %10; color: %8; }
QPushButton#PrimaryBtn:disabled {
    background-color: %4;
    color: %12;
    border: none;
}

QPushButton#TonalBtn {
    background-color: %9;
    color: %10;
    border: none;
    border-radius: 16px;
}
QPushButton#TonalBtn:hover { background-color: %5; color: %11; }

QPushButton#GhostBtn {
    background-color: %4;
    border: none;
    color: %11;
    border-radius: 16px;
}
QPushButton#GhostBtn:hover { background-color: %5; }

QPushButton#NavCatBtn {
    background-color: transparent;
    border: none;
    border-radius: 14px;
    text-align: left;
    padding: 10px 14px;
    color: %12;
    font-weight: 600;
}
QPushButton#NavCatBtn:hover { background-color: %4; color: %11; }
QPushButton#NavCatBtn:checked {
    background-color: %9;
    color: %10;
}

QPushButton#PillBtn {
    background-color: %4;
    color: %12;
    border: none;
    border-radius: 14px;
    padding: )QSS" + pad_pill + R"QSS(;
    font-size: 12px;
}
QPushButton#PillBtn:hover { background-color: %5; color: %11; }
QPushButton#PillBtn:checked {
    background-color: %9;
    color: %10;
}

QPushButton#DangerBtn {
    background-color: %14;
    color: %15;
    border: none;
    border-radius: 16px;
}
QPushButton#DangerBtn:hover { background-color: %15; color: %13; }

QLineEdit, QSpinBox, QDoubleSpinBox, QTextEdit, QPlainTextEdit {
    background-color: %4;
    color: %11;
    border: none;
    border-radius: 14px;
    padding: )QSS" + pad_inp + R"QSS(;
    selection-background-color: %9;
    selection-color: %10;
}
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QTextEdit:focus {
    background-color: %5;
}
QSpinBox::up-button, QSpinBox::down-button,
QDoubleSpinBox::up-button, QDoubleSpinBox::down-button {
    background: transparent;
    border: none;
    width: 16px;
}

QListWidget, QTableWidget {
    background-color: %2;
    color: %11;
    border: none;
    border-radius: 16px;
    outline: 0;
}
QListWidget::item {
    padding: 7px 10px;
    border-radius: 8px;
}
QListWidget::item:selected {
    background-color: %9;
    color: %10;
}

QHeaderView::section {
    background-color: %4;
    color: %12;
    border: none;
    padding: 7px 8px;
    font-weight: 600;
}

QScrollArea {
    background: transparent;
    border: none;
}

QScrollBar:vertical {
    background: transparent;
    width: 7px;
    margin: 4px 2px;
}
QScrollBar::handle:vertical {
    background: %6;
    border-radius: 3px;
    min-height: 24px;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }

QSlider::groove:horizontal {
    height: 6px;
    border-radius: 3px;
    background: %5;
}
QSlider::sub-page:horizontal {
    background: %7;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    width: 16px;
    height: 16px;
    margin: -5px 0;
    border-radius: 8px;
    background: %7;
    border: none;
}

QSlider::groove:vertical {
    width: 6px;
    border-radius: 3px;
    background: %5;
}
QSlider::add-page:vertical {
    background: %7;
    border-radius: 3px;
}
QSlider::handle:vertical {
    width: 16px;
    height: 16px;
    margin: 0 -5px;
    border-radius: 8px;
    background: %7;
    border: none;
}
)QSS")
        .arg(p.bg.name(), p.surface_low.name(), p.surface.name(), p.surface_high.name(),
             p.surface_highest.name(), p.outline_variant.name(), p.primary.name(),
             p.on_primary.name(), p.primary_container.name(), p.on_primary_container.name(),
             p.text.name(), p.text_muted.name(), p.error_surface.name(),
             p.error_container.name(), p.error_text.name());
}

void apply_material3_theme(QApplication& app, AppTheme theme, UiDensity density) {
    g_theme = theme;
    g_density = density;
    const auto& p = dynamic_palette_for(theme);

    QPalette qp;
    qp.setColor(QPalette::Window, p.bg);
    qp.setColor(QPalette::WindowText, p.text);
    qp.setColor(QPalette::Base, p.surface);
    qp.setColor(QPalette::AlternateBase, p.surface_high);
    qp.setColor(QPalette::Text, p.text);
    qp.setColor(QPalette::Button, p.surface_high);
    qp.setColor(QPalette::ButtonText, p.text);
    qp.setColor(QPalette::Highlight, p.primary_container);
    qp.setColor(QPalette::HighlightedText, p.on_primary_container);
    app.setPalette(qp);

    app.setStyleSheet(build_m3_stylesheet(p, density));
}

}  // namespace perry::ui
