#pragma once

#include <QColor>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>

#include <array>
#include <vector>

#include "phantom_air/constants.hpp"
#include "phantom_air/models.hpp"
#include "theme.hpp"

class QPainter;

namespace phantom_air::gui {

struct BulbPair {
    QColor left;
    QColor right;
};

struct SvgPart {
    QString id;
    QColor fill;
    double fill_opacity = 1.0;
    QPainterPath path;
    QPointF center;
};

class MouseSvgModel {
public:
    bool load();

    QRectF view_box{0.0, 0.0, 647.0, 1276.0};
    std::vector<SvgPart> parts;

    const SvgPart* chassis = nullptr;
    const SvgPart* trim_left = nullptr;
    const SvgPart* trim_right = nullptr;
    std::vector<const SvgPart*> left_hexes;
    const SvgPart* plate_left = nullptr;
    const SvgPart* rim_left = nullptr;
    std::vector<const SvgPart*> right_hexes;
    const SvgPart* plate_right = nullptr;
    const SvgPart* rim_right = nullptr;
    const SvgPart* center_seam_well = nullptr;
    std::vector<const SvgPart*> wheel_details;
    const SvgPart* dpi_housing = nullptr;
    const SvgPart* dpi_cap = nullptr;
    const SvgPart* forward_base = nullptr;
    const SvgPart* forward_cap = nullptr;
    const SvgPart* back_base = nullptr;
    const SvgPart* back_cap = nullptr;
    std::vector<const SvgPart*> decals_left;
    std::vector<const SvgPart*> decals_right;
    std::vector<const SvgPart*> logo_parts;

    QPainterPath plate_left_cutout;
    QPainterPath plate_right_cutout;
};

const MouseSvgModel& shared_mouse_svg();

// Compute instantaneous (Left Bulb, Right Bulb) hardware or custom-sequence colors.
double custom_sequence_steps_per_sec(int speed);

BulbPair evaluate_two_bulbs(double elapsed_sec,
                            const LightingSettings& l,
                            const std::array<DpiStage, kDpiStageCount>& stages,
                            int active_dpi_stage,
                            double reactive_flash_age_sec = -1.0);

void paint_two_bulb_top_chambers(QPainter& p,
                                 const MouseSvgModel& model,
                                 const BulbPair& bulbs,
                                 int brightness,
                                 const QColor& dpi_stage_color,
                                 MouseFinish finish = MouseFinish::White,
                                 bool logo_connected = false,
                                 bool include_lower_body_and_side_buttons = true);

bool lighting_mode_obeys_primary_color_on_hw(LightingMode mode);

}  // namespace phantom_air::gui
