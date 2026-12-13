#include "theme.hpp"

#include <QApplication>
#include <QPalette>

namespace phantom_air::gui {

namespace {

AppTheme g_current_theme = AppTheme::MidnightBlue;

const DynamicPalette kBluePalette = {
    QColor("#0B0D12"), QColor("#13161E"), QColor("#181C24"), QColor("#212633"),
    QColor("#293040"), QColor("#333B4E"),
    QColor("#8AB4F8"), QColor("#062E6F"), QColor("#1D375C"), QColor("#D3E3FD"),
    QColor("#E6E8EE"), QColor("#9CA3B4"),
    QColor("#231619"), QColor("#3E1C21"), QColor("#F2B8B5"),
};

const DynamicPalette kCrimsonPalette = {
    QColor("#100B0D"), QColor("#171114"), QColor("#1E1518"), QColor("#281C21"),
    QColor("#332329"), QColor("#402C34"),
    QColor("#FFB4AB"), QColor("#5F0E15"), QColor("#561B22"), QColor("#FFDAD6"),
    QColor("#F2E8EA"), QColor("#B69FA4"),
    QColor("#291316"), QColor("#4B1A20"), QColor("#FF8A80"),
};

const DynamicPalette kAmberPalette = {
    QColor("#0D0C09"), QColor("#14130E"), QColor("#1B1913"), QColor("#25221A"),
    QColor("#302C21"), QColor("#3D382A"),
    QColor("#E6C97A"), QColor("#2D2202"), QColor("#3D3217"), QColor("#FDECB4"),
    QColor("#EAE8E3"), QColor("#A5A39D"),
    QColor("#241718"), QColor("#411D21"), QColor("#F2B8B5"),
};

const DynamicPalette kEmeraldPalette = {
    QColor("#090E0C"), QColor("#101714"), QColor("#151F1B"), QColor("#1D2A25"),
    QColor("#25362F"), QColor("#30453D"),
    QColor("#7CE2B2"), QColor("#043824"), QColor("#164633"), QColor("#C6F6DF"),
    QColor("#E5EEE9"), QColor("#98AEA4"),
    QColor("#231619"), QColor("#3E1C21"), QColor("#F2B8B5"),
};

const DynamicPalette kVioletPalette = {
    QColor("#0C0B11"), QColor("#14121B"), QColor("#1A1824"), QColor("#232030"),
    QColor("#2C293C"), QColor("#38344B"),
    QColor("#D0BCFF"), QColor("#381E72"), QColor("#4A367A"), QColor("#EADDFF"),
    QColor("#EBE8F2"), QColor("#A69FB5"),
    QColor("#25161B"), QColor("#411C26"), QColor("#F2B8B5"),
};

const DynamicPalette kMonoPalette = {
    QColor("#0A0B0D"), QColor("#121316"), QColor("#17191D"), QColor("#212329"),
    QColor("#2A2D34"), QColor("#353942"),
    QColor("#D8DCE3"), QColor("#16181D"), QColor("#31353E"), QColor("#F1F4F9"),
    QColor("#ECEDF0"), QColor("#9DA3AE"),
    QColor("#231619"), QColor("#3E1C21"), QColor("#F2B8B5"),
};

const FinishVisuals kWhiteFinishVisuals = {
    QColor("#3EA8FF"),
    {{QColor("#8AB4F8"), QColor("#80DEEA"), QColor("#80CBC4"),
      QColor("#9FA8DA"), QColor("#B39DDB"), QColor("#78D9EC")}},
};

const FinishVisuals kRedFinishVisuals = {
    QColor("#FFD54F"),
    {{QColor("#FFB4AB"), QColor("#FFCC80"), QColor("#FFAB91"),
      QColor("#F48FB1"), QColor("#FFE082"), QColor("#FF9E80")}},
};

const FinishVisuals kBlackFinishVisuals = {
    QColor("#FFD54F"),
    {{QColor("#FFE082"), QColor("#FFD54F"), QColor("#C5E1A5"),
      QColor("#E6D7A8"), QColor("#FFF59D"), QColor("#A5D6A7")}},
};

}  // namespace

MouseFinish mouse_finish_from_string(std::string_view s) {
    if (s == "red") return MouseFinish::Red;
    if (s == "black") return MouseFinish::Black;
    return MouseFinish::White;
}

std::string_view to_string(MouseFinish finish) {
    switch (finish) {
        case MouseFinish::White: return "white";
        case MouseFinish::Red: return "red";
        case MouseFinish::Black: return "black";
    }
    return "white";
}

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
    return dynamic_palette_for(g_current_theme);
}

AppTheme current_app_theme() {
    return g_current_theme;
}

const FinishVisuals& finish_visuals_for(MouseFinish finish) {
    switch (finish) {
        case MouseFinish::White: return kWhiteFinishVisuals;
        case MouseFinish::Red: return kRedFinishVisuals;
        case MouseFinish::Black: return kBlackFinishVisuals;
    }
    return kWhiteFinishVisuals;
}

QString build_m3_stylesheet(const DynamicPalette& p) {
    return QString(R"QSS(
QMainWindow, QDialog {
    background-color: %1;
    color: %11;
}

QWidget {
    color: %11;
    font-family: "Google Sans", "Inter", "Noto Sans", "Cantarell", "DejaVu Sans", sans-serif;
    font-size: 13px;
}

QFrame#NavPill {
    background-color: %2;
    border: none;
    border-radius: 28px;
}

QFrame#M3Sheet {
    background-color: %3;
    border: none;
    border-radius: 22px;
}

QFrame#M3SubSheet {
    background-color: %4;
    border: none;
    border-radius: 16px;
}

QFrame#M3MouseStage {
    background-color: %2;
    border: none;
    border-radius: 24px;
}

QFrame#M3DangerSheet {
    background-color: %13;
    border: none;
    border-radius: 22px;
}

QFrame#SnackbarPill {
    background-color: %5;
    border: none;
    border-radius: 16px;
}

QWidget#DropdownPopupHost {
    background-color: transparent;
    border: none;
}

QFrame#DropdownPopupInner {
    background-color: %5;
    border: none;
    border-radius: 18px;
}

QFrame#M3DialogCard {
    background-color: %3;
    border: 1px solid %6;
    border-radius: 20px;
}

QFrame#M3DialogCard QListWidget {
    background-color: %2;
    border: none;
    border-radius: 14px;
    padding: 6px;
    color: %11;
}

QFrame#M3DialogCard QListWidget::item {
    color: %11;
    padding: 9px 12px;
    border-radius: 12px;
}

QFrame#M3DialogCard QListWidget::item:selected {
    background-color: %9;
    color: %10;
}

QLabel#SubHeading {
    color: %11;
    font-size: 15px;
    font-weight: 700;
}

QLabel#PageTitle {
    color: %11;
    font-size: 22px;
    font-weight: 700;
}

QLabel#SectionTitle {
    color: %11;
    font-size: 15px;
    font-weight: 700;
}

QLabel#SubTitle {
    color: %12;
    font-size: 13px;
}

QLabel#Caption {
    color: %12;
    font-size: 12px;
}

QLabel#BigStat {
    color: %7;
    font-size: 26px;
    font-weight: 700;
}

QLabel#StatusPill {
    background-color: %4;
    color: %11;
    border: none;
    border-radius: 14px;
    padding: 6px 12px;
    font-size: 12px;
    font-weight: 600;
}

QPushButton {
    background-color: %4;
    border: none;
    border-radius: 16px;
    padding: 9px 16px;
    color: %11;
    font-size: 13px;
    font-weight: 600;
}
QPushButton:hover {
    background-color: %5;
}
QPushButton:pressed {
    background-color: %2;
}
QPushButton:disabled {
    background-color: %2;
    color: #575E6E;
}

QPushButton#DropdownTrigger {
    background-color: %5;
    border: none;
    border-radius: 14px;
    padding: 10px 14px;
    color: %11;
    font-size: 13px;
    font-weight: 600;
    text-align: left;
}
QPushButton#DropdownTrigger:hover {
    background-color: %6;
}
QPushButton#DropdownTrigger:disabled {
    background-color: %2;
    color: #575E6E;
}

QPushButton#FabBtn {
    background-color: %7;
    border: none;
    border-radius: 16px;
    color: %8;
    font-size: 14px;
    font-weight: 700;
    padding: 13px 22px;
}
QPushButton#FabBtn:hover {
    background-color: %10;
}
QPushButton#FabBtn:disabled {
    background-color: %4;
    color: %12;
}

QPushButton#TonalBtn {
    background-color: %9;
    border: none;
    border-radius: 18px;
    color: %10;
    font-size: 13px;
    font-weight: 600;
    padding: 9px 18px;
}
QPushButton#TonalBtn:hover {
    background-color: %5;
    color: %11;
}

QPushButton#GhostBtn {
    background-color: transparent;
    border: none;
    border-radius: 14px;
    color: %7;
    font-size: 13px;
    font-weight: 600;
    padding: 7px 12px;
}
QPushButton#GhostBtn:hover {
    background-color: %9;
}
QPushButton#GhostBtn:disabled {
    background-color: transparent;
    color: #575E6E;
}

QPushButton#DangerBtn {
    background-color: %14;
    border: none;
    border-radius: 16px;
    color: %15;
    padding: 9px 16px;
}
QPushButton#DangerBtn:hover {
    background-color: #5A242B;
}

QPushButton#RecordBtn {
    background-color: %5;
    border: none;
    border-radius: 16px;
    color: %11;
}
QPushButton#RecordBtn:checked {
    background-color: #5D1F26;
    color: #FAD2CF;
}

QPushButton#PillBtn {
    background-color: %4;
    border: none;
    border-radius: 16px;
    padding: 8px 14px;
    color: %12;
    font-size: 13px;
    font-weight: 600;
}
QPushButton#PillBtn:hover {
    background-color: %5;
    color: %11;
}
QPushButton#PillBtn:checked {
    background-color: %9;
    color: %10;
}

QPushButton#StageRowBtn {
    background-color: %4;
    border: none;
    border-radius: 16px;
    padding: 10px 14px;
    color: %11;
    font-size: 13px;
    font-weight: 600;
    text-align: left;
}
QPushButton#StageRowBtn:hover {
    background-color: %5;
}
QPushButton#StageRowBtn:checked {
    background-color: %9;
    color: %10;
}

QLineEdit, QSpinBox, QTextEdit, QListWidget, QTableWidget {
    background-color: %5;
    border: none;
    border-radius: 14px;
    color: %11;
    padding: 8px 12px;
    font-size: 13px;
    selection-background-color: %9;
    selection-color: %10;
}
QLineEdit:focus, QSpinBox:focus, QTextEdit:focus {
    background-color: %6;
}
QLineEdit:disabled, QSpinBox:disabled {
    background-color: %2;
    color: #575E6E;
}

QSpinBox {
    padding-right: 26px;
}
QSpinBox::up-button, QSpinBox::down-button {
    background-color: %4;
    border: none;
    width: 22px;
    border-radius: 6px;
    margin: 2px;
}
QSpinBox::up-button:hover, QSpinBox::down-button:hover {
    background-color: %6;
}
QSpinBox::up-arrow {
    image: none;
    width: 0px;
    height: 0px;
    border-left: 4px solid transparent;
    border-right: 4px solid transparent;
    border-bottom: 5px solid %12;
}
QSpinBox::down-arrow {
    image: none;
    width: 0px;
    height: 0px;
    border-left: 4px solid transparent;
    border-right: 4px solid transparent;
    border-top: 5px solid %12;
}

QSlider::groove:horizontal {
    height: 10px;
    background: %5;
    border-radius: 5px;
}
QSlider::sub-page:horizontal {
    background: %7;
    border-radius: 5px;
}
QSlider::handle:horizontal {
    background: %10;
    border: none;
    width: 20px;
    height: 20px;
    margin: -5px 0;
    border-radius: 10px;
}
QSlider::handle:horizontal:hover {
    background: #FFFFFF;
}

QHeaderView::section {
    background-color: %4;
    color: %12;
    border: none;
    padding: 8px 10px;
    font-size: 12px;
    font-weight: 700;
}

QTableWidget {
    gridline-color: transparent;
    alternate-background-color: %3;
}
QTableWidget::item {
    padding: 8px 10px;
}
QTableWidget::item:selected {
    background-color: %9;
    color: %10;
}

QListWidget {
    background-color: transparent;
    padding: 2px;
}
QListWidget::item {
    padding: 9px 12px;
    border-radius: 12px;
    margin-bottom: 2px;
}
QListWidget::item:hover {
    background-color: %6;
}
QListWidget::item:selected {
    background-color: %9;
    color: %10;
}

QScrollArea {
    background-color: transparent;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 4px 0;
}
QScrollBar::handle:vertical {
    background: %5;
    border-radius: 4px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: %6;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
)QSS")
        .arg(p.bg.name())
        .arg(p.surface_low.name())
        .arg(p.surface.name())
        .arg(p.surface_high.name())
        .arg(p.dropdown_bg.name())
        .arg(p.dropdown_hover.name())
        .arg(p.primary.name())
        .arg(p.on_primary.name())
        .arg(p.primary_container.name())
        .arg(p.on_primary_container.name())
        .arg(p.text.name())
        .arg(p.text_muted.name())
        .arg(p.danger_bg.name())
        .arg(p.danger_btn.name())
        .arg(p.error_text.name());
}

void apply_material3_theme(QApplication& app, AppTheme theme) {
    g_current_theme = theme;
    const auto& p = dynamic_palette_for(theme);

    app.setStyle("Fusion");
    QPalette pal;
    pal.setColor(QPalette::Window, p.bg);
    pal.setColor(QPalette::WindowText, p.text);
    pal.setColor(QPalette::Base, p.dropdown_bg);
    pal.setColor(QPalette::AlternateBase, p.surface);
    pal.setColor(QPalette::ToolTipBase, p.dropdown_bg);
    pal.setColor(QPalette::ToolTipText, p.text);
    pal.setColor(QPalette::Text, p.text);
    pal.setColor(QPalette::Button, p.surface_high);
    pal.setColor(QPalette::ButtonText, p.text);
    pal.setColor(QPalette::Highlight, p.primary_container);
    pal.setColor(QPalette::HighlightedText, p.on_primary_container);
    app.setPalette(pal);

    app.setStyleSheet(build_m3_stylesheet(p));
}

}  // namespace phantom_air::gui
