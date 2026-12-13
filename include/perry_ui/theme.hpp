#pragma once

#include <QColor>
#include <QString>
#include <array>
#include <string_view>

class QApplication;

namespace perry::ui {

enum class AppTheme {
    MidnightBlue,
    CrimsonRose,
    AmberGold,
    EmeraldTeal,
    VioletAmethyst,
    Monochrome,
};

enum class UiDensity {
    Comfortable,
    Compact,
};

struct DynamicPalette {
    QColor bg;
    QColor surface_low;
    QColor surface;
    QColor surface_high;
    QColor surface_highest;
    QColor outline_variant;
    QColor primary;
    QColor on_primary;
    QColor primary_container;
    QColor on_primary_container;
    QColor text;
    QColor text_muted;
    QColor error_surface;
    QColor error_container;
    QColor error_text;
    QColor success;
};

AppTheme app_theme_from_string(std::string_view s);
std::string_view to_string(AppTheme theme);
QString app_theme_label(AppTheme theme);
const std::array<AppTheme, 6>& all_app_themes();

const DynamicPalette& dynamic_palette_for(AppTheme theme);
const DynamicPalette& current_dynamic_palette();
AppTheme current_app_theme();
UiDensity current_ui_density();

QString build_m3_stylesheet(const DynamicPalette& pal, UiDensity density = UiDensity::Comfortable);
void apply_material3_theme(QApplication& app,
                           AppTheme theme,
                           UiDensity density = UiDensity::Comfortable);

}  // namespace perry::ui
