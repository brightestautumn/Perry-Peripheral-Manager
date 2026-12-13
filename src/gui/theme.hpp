#pragma once

#include <QColor>
#include <QString>

#include <array>
#include <string_view>

class QApplication;

namespace phantom_air::gui {

enum class MouseFinish {
    White,
    Red,
    Black,
};

enum class AppTheme {
    MidnightBlue,
    CrimsonRose,
    AmberGold,
    EmeraldTeal,
    VioletAmethyst,
    Monochrome,
};

struct DynamicPalette {
    QColor bg;
    QColor surface_low;
    QColor surface;
    QColor surface_high;
    QColor dropdown_bg;
    QColor dropdown_hover;
    QColor primary;
    QColor on_primary;
    QColor primary_container;
    QColor on_primary_container;
    QColor text;
    QColor text_muted;
    QColor danger_bg;
    QColor danger_btn;
    QColor error_text;
};

struct FinishVisuals {
    QColor svg_highlight;
    std::array<QColor, 6> label_palette;
};

MouseFinish mouse_finish_from_string(std::string_view s);
std::string_view to_string(MouseFinish finish);

AppTheme app_theme_from_string(std::string_view s);
std::string_view to_string(AppTheme theme);
QString app_theme_label(AppTheme theme);
const std::array<AppTheme, 6>& all_app_themes();

const DynamicPalette& dynamic_palette_for(AppTheme theme);
const DynamicPalette& current_dynamic_palette();
AppTheme current_app_theme();
const FinishVisuals& finish_visuals_for(MouseFinish finish);

void apply_material3_theme(QApplication& app, AppTheme theme = AppTheme::MidnightBlue);
QString build_m3_stylesheet(const DynamicPalette& pal);

}  // namespace phantom_air::gui
