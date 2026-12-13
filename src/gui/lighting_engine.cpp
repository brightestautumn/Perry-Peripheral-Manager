#include "lighting_engine.hpp"

#include <QFile>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QRadialGradient>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phantom_air::gui {

namespace {

constexpr std::array<const char*, 7> kFactoryPaletteHex = {
    "#1C6EFF", "#00E5FF", "#28FF6B", "#FFE11A", "#FF2A2A", "#F038FF", "#8844FF",
};

QColor scale_col(const QColor& c, double factor) {
    factor = std::clamp(factor, 0.0, 1.15);
    return QColor(
        std::min(255, static_cast<int>(std::llround(c.red() * factor))),
        std::min(255, static_cast<int>(std::llround(c.green() * factor))),
        std::min(255, static_cast<int>(std::llround(c.blue() * factor))));
}

QColor lerp_col(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor(
        static_cast<int>(std::llround(a.red() + (b.red() - a.red()) * t)),
        static_cast<int>(std::llround(a.green() + (b.green() - a.green()) * t)),
        static_cast<int>(std::llround(a.blue() + (b.blue() - a.blue()) * t)));
}

QColor bright_spectrum(double h_norm) {
    double h = std::fmod(h_norm, 1.0);
    if (h < 0.0) h += 1.0;
    return QColor::fromHsvF(static_cast<float>(h), 0.90f, 0.96f);
}

QPainterPath parse_svg_path(const QString& d) {
    QPainterPath path;
    const int n = d.size();
    int idx = 0;

    auto skip_sep = [&]() {
        while (idx < n && (d[idx].isSpace() || d[idx] == ',')) ++idx;
    };
    auto has_number = [&]() -> bool {
        skip_sep();
        if (idx >= n) return false;
        QChar ch = d[idx];
        return ch.isDigit() || ch == '-' || ch == '+' || ch == '.';
    };
    auto next_number = [&]() -> double {
        skip_sep();
        int start = idx;
        if (idx < n && (d[idx] == '-' || d[idx] == '+')) ++idx;
        while (idx < n && d[idx].isDigit()) ++idx;
        if (idx < n && d[idx] == '.') {
            ++idx;
            while (idx < n && d[idx].isDigit()) ++idx;
        }
        if (idx < n && (d[idx] == 'e' || d[idx] == 'E')) {
            ++idx;
            if (idx < n && (d[idx] == '-' || d[idx] == '+')) ++idx;
            while (idx < n && d[idx].isDigit()) ++idx;
        }
        return QStringView(d).mid(start, idx - start).toDouble();
    };

    QChar cmd = 'M';
    double cx = 0.0;
    double cy = 0.0;
    while (idx < n) {
        skip_sep();
        if (idx >= n) break;
        if (d[idx].isLetter()) {
            cmd = d[idx++];
            if (cmd == 'Z' || cmd == 'z') {
                path.closeSubpath();
                continue;
            }
        }
        if (!has_number()) continue;
        switch (cmd.toLatin1()) {
            case 'M':
                cx = next_number();
                cy = next_number();
                path.moveTo(cx, cy);
                cmd = 'L';
                break;
            case 'L':
                cx = next_number();
                cy = next_number();
                path.lineTo(cx, cy);
                break;
            case 'H':
                cx = next_number();
                path.lineTo(cx, cy);
                break;
            case 'V':
                cy = next_number();
                path.lineTo(cx, cy);
                break;
            case 'C': {
                double x1 = next_number(), y1 = next_number();
                double x2 = next_number(), y2 = next_number();
                cx = next_number();
                cy = next_number();
                path.cubicTo(x1, y1, x2, y2, cx, cy);
                break;
            }
            default:
                ++idx;
                break;
        }
    }
    return path;
}

void paint_single_chamber(QPainter& p,
                          const SvgPart* plate,
                          const QPainterPath& clip_path,
                          const std::vector<const SvgPart*>& hexes,
                          const QColor& bulb_color,
                          const QPointF& bulb_center,
                          double bright_scale,
                          const SvgPart* trim,
                          const SvgPart* rim,
                          MouseFinish finish) {
    if (!plate) return;
    const bool lit = (bright_scale > 0.01 &&
                      (bulb_color.red() > 2 || bulb_color.green() > 2 || bulb_color.blue() > 2));

    QColor trim_col = QColor("#E3E7EE");
    QColor shell_base = QColor("#121418");
    QColor bezel_col(22, 24, 29, 246);
    if (finish == MouseFinish::Red) {
        trim_col = QColor("#A81624");
        shell_base = QColor("#171214");
        bezel_col = QColor(24, 18, 20, 246);
    } else if (finish == MouseFinish::Black) {
        trim_col = QColor("#2B2E35");
        shell_base = QColor("#17191D");
        bezel_col = QColor(28, 30, 36, 246);
    } else if (trim) {
        trim_col = trim->fill;
    }

    if (trim) {
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(trim_col);
        p.drawPath(trim->path);
        p.restore();
    }

    p.save();
    p.setClipPath(clip_path);

    p.fillRect(plate->path.boundingRect(), shell_base);

    if (lit) {
        // Restrained physical bulb diffuser gradient without excessive screen-space glare
        QRadialGradient bulb_grad(bulb_center, 152.0);
        QColor core = lerp_col(bulb_color, QColor(255, 255, 240), 0.22);
        core.setAlpha(static_cast<int>(195 * bright_scale));
        QColor mid = bulb_color;
        mid.setAlpha(static_cast<int>(140 * bright_scale));
        QColor outer = bulb_color;
        outer.setAlpha(static_cast<int>(35 * bright_scale));

        bulb_grad.setColorAt(0.0, core);
        bulb_grad.setColorAt(0.35, mid);
        bulb_grad.setColorAt(0.75, outer);
        bulb_grad.setColorAt(1.0, QColor(16, 18, 22, 0));

        p.setPen(Qt::NoPen);
        p.setBrush(bulb_grad);
        p.drawRect(QRectF(0.0, 0.0, 647.0, 380.0));

        QLinearGradient vertical_cutoff(0.0, 270.0, 0.0, 365.0);
        vertical_cutoff.setColorAt(0.0, QColor(15, 17, 21, 0));
        vertical_cutoff.setColorAt(0.7, QColor(15, 17, 21, 215));
        vertical_cutoff.setColorAt(1.0, QColor(15, 17, 21, 255));
        p.setBrush(vertical_cutoff);
        p.drawRect(QRectF(0.0, 270.0, 647.0, 320.0));
    }

    for (const SvgPart* hex : hexes) {
        if (lit) {
            double dx = hex->center.x() - bulb_center.x();
            double dy = hex->center.y() - bulb_center.y();
            double dist = std::sqrt(dx * dx + dy * dy);
            double radial_k = std::clamp(1.0 - dist / 160.0, 0.0, 1.0);
            radial_k = radial_k * radial_k * (3.0 - 2.0 * radial_k);
            double vertical_gate = std::clamp((348.0 - hex->center.y()) / 66.0, 0.0, 1.0);
            double intensity = radial_k * vertical_gate * bright_scale;

            if (intensity > 0.02) {
                QColor fill_c = lerp_col(bulb_color, QColor(255, 255, 240), 0.16 * intensity);
                fill_c.setAlpha(static_cast<int>(185 * intensity));
                p.setPen(Qt::NoPen);
                p.setBrush(fill_c);
                p.drawPath(hex->path);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#1A1E25"));
                p.drawPath(hex->path);
            }
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(hex->fill);
            p.drawPath(hex->path);
        }
    }

    QColor smoked_shell = shell_base;
    smoked_shell.setAlpha(lit ? 126 : 235);
    p.setPen(Qt::NoPen);
    p.setBrush(smoked_shell);
    p.drawPath(plate->path);

    // Solid dark bezel frame hugging edges of left/right click plates
    QPen dark_outer_rim(bezel_col, 38.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(dark_outer_rim);
    p.setBrush(Qt::NoBrush);
    p.drawPath(plate->path);

    p.setPen(QPen(shell_base, 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(plate->path);

    p.restore();

    if (rim) {
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(rim->fill);
        p.drawPath(rim->path);
        p.restore();
    }
}

}  // namespace

bool MouseSvgModel::load() {
    QFile file(":/assets/mouse_phantom_air.svg");
    if (!file.open(QIODevice::ReadOnly)) return false;

    QXmlStreamReader xml(&file);
    parts.clear();
    left_hexes.clear();
    right_hexes.clear();
    wheel_details.clear();
    decals_left.clear();
    decals_right.clear();
    logo_parts.clear();

    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        if (xml.name() == QLatin1String("svg")) {
            QString vb = xml.attributes().value("viewBox").toString();
            auto comps = vb.split(' ', Qt::SkipEmptyParts);
            if (comps.size() == 4) {
                view_box = QRectF(comps[0].toDouble(), comps[1].toDouble(),
                                  comps[2].toDouble(), comps[3].toDouble());
            }
        } else if (xml.name() == QLatin1String("path")) {
            SvgPart part;
            part.id = xml.attributes().value("id").toString();
            QString fill_str = xml.attributes().value("fill").toString();
            part.fill = (fill_str.isEmpty() || fill_str.startsWith("url("))
                            ? QColor("#080E11")
                            : QColor(fill_str);
            QString op_str = xml.attributes().value("fill-opacity").toString();
            part.fill_opacity = op_str.isEmpty() ? 1.0 : op_str.toDouble();
            part.path = parse_svg_path(xml.attributes().value("d").toString());
            part.center = part.path.boundingRect().center();
            parts.push_back(std::move(part));
        }
    }

    for (const auto& part : parts) {
        const QString& id = part.id;
        if (id == "chassis") chassis = &part;
        else if (id == "trim-left") trim_left = &part;
        else if (id == "trim-right") trim_right = &part;
        else if (id.startsWith("hex-left-")) left_hexes.push_back(&part);
        else if (id == "plate-left") plate_left = &part;
        else if (id == "rim-left") rim_left = &part;
        else if (id.startsWith("hex-right-")) right_hexes.push_back(&part);
        else if (id == "plate-right") plate_right = &part;
        else if (id == "rim-right") rim_right = &part;
        else if (id == "center-seam-well") center_seam_well = &part;
        else if (id.startsWith("wheel-")) wheel_details.push_back(&part);
        else if (id == "dpi-housing") dpi_housing = &part;
        else if (id == "dpi-cap") dpi_cap = &part;
        else if (id == "forward-base") forward_base = &part;
        else if (id == "forward-cap") forward_cap = &part;
        else if (id == "back-base") back_base = &part;
        else if (id == "back-cap") back_cap = &part;
        else if (id.startsWith("decal-left-")) decals_left.push_back(&part);
        else if (id.startsWith("decal-right-")) decals_right.push_back(&part);
        else if (id.startsWith("logo-")) logo_parts.push_back(&part);
    }

    QPainterPath cutouts;
    if (center_seam_well) cutouts = cutouts.united(center_seam_well->path);
    if (dpi_housing) cutouts = cutouts.united(dpi_housing->path);
    if (plate_left) plate_left_cutout = plate_left->path.subtracted(cutouts);
    if (plate_right) plate_right_cutout = plate_right->path.subtracted(cutouts);

    return chassis != nullptr && plate_left != nullptr && plate_right != nullptr;
}

const MouseSvgModel& shared_mouse_svg() {
    static const MouseSvgModel model = []() {
        MouseSvgModel m;
        m.load();
        return m;
    }();
    return model;
}

bool lighting_mode_obeys_primary_color_on_hw(LightingMode mode) {
    return mode == LightingMode::SingleStatic ||
           mode == LightingMode::SingleBreathing;
}

namespace {

QColor smooth_morph_color(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    double s = 0.5 - 0.5 * std::cos(std::numbers::pi * t);
    float ha = 0.0f, sa = 0.0f, va = 0.0f;
    float hb = 0.0f, sb = 0.0f, vb = 0.0f;
    a.getHsvF(&ha, &sa, &va);
    b.getHsvF(&hb, &sb, &vb);
    if (sa > 0.20f && sb > 0.20f && va > 0.12f && vb > 0.12f && ha >= 0.0f && hb >= 0.0f) {
        double dh = static_cast<double>(hb - ha);
        if (dh > 0.5) dh -= 1.0;
        if (dh < -0.5) dh += 1.0;
        double h = std::fmod(ha + dh * s + 1.0, 1.0);
        double sat = sa + (sb - sa) * s;
        double val = va + (vb - va) * s;
        return QColor::fromHsvF(static_cast<float>(h), static_cast<float>(sat), static_cast<float>(val));
    }
    return lerp_col(a, b, s);
}

QColor pick_palette_color(const std::vector<QColor>& pal, int idx, bool rev) {
    int n = static_cast<int>(pal.size());
    if (n <= 0) return QColor(0, 0, 0);
    int m = ((idx % n) + n) % n;
    if (rev) m = (n - 1) - m;
    return pal[static_cast<std::size_t>(m)];
}

}  // namespace

BulbPair evaluate_two_bulbs(double elapsed_sec,
                            const LightingSettings& l,
                            const std::array<DpiStage, kDpiStageCount>& stages,
                            int active_dpi_stage,
                            double reactive_flash_age_sec) {
    if (l.mode == LightingMode::Off || l.brightness == 0) {
        return {QColor(0, 0, 0), QColor(0, 0, 0)};
    }

    const double tempo = 0.55 + 0.18 * static_cast<double>(std::clamp(l.speed, 0, 5));
    const double t = elapsed_sec * tempo;
    const bool rev = (l.direction == 1) ||
                     (l.direction == 2 && (static_cast<int>(std::floor(t / 3.0)) % 2) == 1);
    const bool overwrite = (l.direction == 3);

    const QColor active_stage_col(QString::fromStdString(
        stages[static_cast<std::size_t>(std::clamp(active_dpi_stage, 0, 5))].color));
    const QColor primary_col(QString::fromStdString(l.color));

    std::vector<QColor> dpi_palette;
    for (const auto& st : stages) {
        if (st.enabled) {
            dpi_palette.emplace_back(QString::fromStdString(st.color));
        }
    }
    if (dpi_palette.empty()) dpi_palette.push_back(active_stage_col);

    std::vector<QColor> user_palette;
    for (std::size_t i = 0; i < kUserColorCount; ++i) {
        if ((l.user_color_mask & (1U << i)) != 0) {
            user_palette.emplace_back(QString::fromStdString(l.user_colors[i]));
        }
    }
    if (user_palette.empty()) {
        user_palette.emplace_back(QString::fromStdString(l.user_colors[0]));
    }

    std::vector<QColor> factory_palette;
    factory_palette.reserve(kFactoryPaletteHex.size());
    for (const char* hex : kFactoryPaletteHex) {
        factory_palette.emplace_back(hex);
    }

    auto breath_envelope = [](double u) -> double {
        u = u - std::floor(u);
        if (u < 0.72) {
            return 0.05 + 0.95 * std::sin(std::numbers::pi * (u / 0.72));
        }
        double tail = (u - 0.72) / 0.28;
        return 0.04 + 0.35 * std::pow(std::sin(std::numbers::pi * tail), 1.6);
    };

    QColor left(0, 0, 0);
    QColor right(0, 0, 0);

    switch (l.mode) {
        case LightingMode::DpiBreathing: {
            const double period = 3.6;
            int idx = static_cast<int>(std::floor(t / period));
            double u = std::fmod(t / period, 1.0);
            left = right = scale_col(pick_palette_color(dpi_palette, idx, rev), breath_envelope(u));
            break;
        }
        case LightingMode::CycleBreathing: {
            const double period = 3.6;
            int idx = static_cast<int>(std::floor(t / period));
            double u = std::fmod(t / period, 1.0);
            left = right = scale_col(pick_palette_color(user_palette, idx, false), breath_envelope(u));
            break;
        }
        case LightingMode::SingleBreathing: {
            const double period = 3.5;
            double u = std::fmod(t / period, 1.0);
            left = right = scale_col(primary_col, breath_envelope(u));
            break;
        }
        case LightingMode::DpiStatic:
            left = right = active_stage_col;
            break;
        case LightingMode::SingleStatic:
            left = right = primary_col;
            break;
        case LightingMode::FlowingWater: {
            const double period = 5.0;
            const double lag = 0.5;
            int r_idx = static_cast<int>(std::floor(t / period));
            double r_rem = std::fmod(t, period);
            double r_blink = (r_rem < 0.14) ? (r_rem / 0.14) : 1.0;

            double tl = std::max(0.0, t - lag);
            int l_idx = static_cast<int>(std::floor(tl / period));
            double l_rem = std::fmod(tl, period);
            double l_blink = (l_rem < 0.14) ? (l_rem / 0.14) : 1.0;

            QColor r_col = pick_palette_color(user_palette, r_idx, rev);
            QColor l_col = overwrite ? r_col : pick_palette_color(user_palette, l_idx, rev);
            if (l.symmetry) {
                left = right = scale_col(r_col, r_blink);
            } else if (rev) {
                left = scale_col(r_col, r_blink);
                right = scale_col(l_col, l_blink);
            } else {
                left = scale_col(l_col, l_blink);
                right = scale_col(r_col, r_blink);
            }
            break;
        }
        case LightingMode::MonoWater: {
            const double period = 3.0;
            const double lag = 0.45;
            int idx = static_cast<int>(std::floor(t / period));
            double r_rem = std::fmod(t, period);
            double r_blink = (r_rem < 0.22) ? (r_rem / 0.22) : (r_rem > period - 0.18 ? (period - r_rem) / 0.18 : 1.0);

            double tl = std::max(0.0, t - lag);
            double l_rem = std::fmod(tl, period);
            double l_blink = (l_rem < 0.22) ? (l_rem / 0.22) : (l_rem > period - 0.18 ? (period - l_rem) / 0.18 : 1.0);

            QColor col = pick_palette_color(user_palette, idx, rev);
            if (l.symmetry) {
                left = right = scale_col(col, r_blink);
            } else if (rev) {
                left = scale_col(col, r_blink);
                right = scale_col(col, l_blink);
            } else {
                left = scale_col(col, l_blink);
                right = scale_col(col, r_blink);
            }
            break;
        }
        case LightingMode::Comet: {
            const double period = 2.0;
            int idx = static_cast<int>(std::floor(t / period));
            double rem = std::fmod(t, period);
            QColor col = pick_palette_color(user_palette, idx, rev);

            auto pulse_half = [](double x, double start, double dur) -> double {
                if (x < start || x > start + dur) return 0.0;
                return std::sin(std::numbers::pi * ((x - start) / dur));
            };

            double lv = pulse_half(rem, 0.0, 0.5);
            double rv = l.symmetry ? lv : pulse_half(rem, 0.5, 0.5);
            if (!l.symmetry && rev) std::swap(lv, rv);
            left = scale_col(col, lv);
            right = scale_col(col, rv);
            break;
        }
        case LightingMode::Neon: {
            double h = t / 18.0;
            left = right = bright_spectrum(h);
            break;
        }
        case LightingMode::Ambilight: {
            const double step_dur = 0.85;
            double h_left = t / (step_dur * 7.0);
            double h_right = l.symmetry ? h_left : (t - step_dur) / (step_dur * 7.0);
            if (!l.symmetry && rev) std::swap(h_left, h_right);
            left = bright_spectrum(h_left);
            right = bright_spectrum(h_right);
            break;
        }
        case LightingMode::Flicker: {
            const double tick_dur = 0.16;
            int tick = static_cast<int>(std::floor(t / tick_dur));
            QColor col = pick_palette_color(factory_palette, tick / 6, false);
            bool is_left = ((tick % 2) == 0);
            left = is_left ? col : QColor(0, 0, 0);
            right = is_left ? QColor(0, 0, 0) : col;
            break;
        }
        case LightingMode::StarTrek:
            left = QColor("#0048FF");
            right = QColor("#00E5FF");
            break;
        case LightingMode::Ripple: {
            const double beat_period = 1.2;
            int beat = static_cast<int>(std::floor(t / beat_period));
            double u = std::fmod(t / beat_period, 1.0);
            QColor col = pick_palette_color(factory_palette, beat / 9, rev);

            double r_env = std::pow(std::max(0.0, std::sin(std::numbers::pi * std::clamp(u / 0.82, 0.0, 1.0))), 1.2);
            double l_env = std::pow(std::max(0.0, std::sin(std::numbers::pi * std::clamp((u - 0.35) / 0.82, 0.0, 1.0))), 1.2);
            if (u < 0.35) {
                l_env = std::max(l_env, std::clamp((0.35 - u) / 0.35, 0.0, 1.0) * 0.45);
            }
            if (rev) std::swap(l_env, r_env);
            left = scale_col(col, l_env);
            right = scale_col(col, r_env);
            break;
        }
        case LightingMode::Reactive: {
            // Native hardware click reaction flashes in active stage / accent color when clicked.
            if (reactive_flash_age_sec >= 0.0 && reactive_flash_age_sec < 0.42) {
                double env = std::pow(1.0 - (reactive_flash_age_sec / 0.42), 1.45);
                left = right = scale_col(active_stage_col, env);
            }
            break;
        }
        case LightingMode::Enraptured: {
            const double step_dur = 1.4;
            int step = static_cast<int>(std::floor(t / step_dur));
            double rem = std::fmod(t, step_dur) / step_dur;
            double blend_f = std::clamp(rem / 0.14, 0.0, 1.0);
            left = smooth_morph_color(pick_palette_color(factory_palette, step - 1, false),
                                      pick_palette_color(factory_palette, step, false), blend_f);
            right = smooth_morph_color(pick_palette_color(factory_palette, step, false),
                                       pick_palette_color(factory_palette, step + 1, false), blend_f);
            break;
        }
        case LightingMode::CycleColor: {
            const double period = 4.0;
            int idx = static_cast<int>(std::floor(t / period));
            double rem = std::fmod(t, period);
            double env = 1.0;
            if (rem > 3.55) env = std::max(0.08, (4.0 - rem) / 0.45);
            else if (rem < 0.35) env = std::max(0.08, rem / 0.35);
            QColor col = lerp_col(pick_palette_color(user_palette, idx, false),
                                  pick_palette_color(user_palette, idx + 1, false),
                                  std::clamp(rem / 3.5, 0.0, 0.25));
            left = right = scale_col(col, env);
            break;
        }
        case LightingMode::Off:
            break;
    }

    return {left, right};
}

void paint_two_bulb_top_chambers(QPainter& p,
                                 const MouseSvgModel& model,
                                 const BulbPair& bulbs,
                                 int brightness,
                                 const QColor&,
                                 MouseFinish finish,
                                 bool logo_connected,
                                 bool include_lower_body_and_side_buttons) {
    const double bright = (brightness <= 0)
                              ? 0.0
                              : (0.28 + 0.72 * (static_cast<double>(std::clamp(brightness, 0, 7)) / 7.0));

    QColor chassis_col("#F4F6F9");
    QColor chassis_edge("#D5DBE4");
    QColor dpi_housing_col("#181B21");
    QColor dpi_cap_col("#F4F6F9");
    QColor side_base_col("#D5DAE3");
    QColor side_cap_col("#F0F2F7");

    if (finish == MouseFinish::Red) {
        chassis_col = QColor("#E22334");
        chassis_edge = QColor("#9C1623");
        dpi_housing_col = QColor("#1C1517");
        dpi_cap_col = QColor("#E8293A");
        side_base_col = QColor("#A81725");
        side_cap_col = QColor("#E8293A");
    } else if (finish == MouseFinish::Black) {
        chassis_col = QColor("#252830");
        chassis_edge = QColor("#363A44");
        dpi_housing_col = QColor("#121317");
        dpi_cap_col = QColor("#2E323A");
        side_base_col = QColor("#15171B");
        side_cap_col = QColor("#2E323A");
    }

    if (model.chassis) {
        p.setPen(QPen(chassis_edge, 1.5));
        p.setBrush(chassis_col);
        p.drawPath(model.chassis->path);
    }

    paint_single_chamber(p, model.plate_left, model.plate_left_cutout,
                         model.left_hexes, bulbs.left, QPointF(200.0, 212.0), bright,
                         model.trim_left, model.rim_left, finish);
    paint_single_chamber(p, model.plate_right, model.plate_right_cutout,
                         model.right_hexes, bulbs.right, QPointF(447.0, 212.0), bright,
                         model.trim_right, model.rim_right, finish);

    if (model.center_seam_well) {
        QColor gap_mix = lerp_col(bulbs.left, bulbs.right, 0.5);
        bool gap_lit = bright > 0.01 && (gap_mix.red() > 3 || gap_mix.green() > 3 || gap_mix.blue() > 3);
        p.save();
        p.setPen(Qt::NoPen);
        if (gap_lit) {
            QLinearGradient g(0.0, 45.0, 0.0, 405.0);
            QColor edge_dark("#0A0D12");
            QColor slit_mid = lerp_col(gap_mix, QColor(255, 255, 235), 0.22);
            slit_mid.setAlpha(static_cast<int>(215 * bright));
            g.setColorAt(0.0, edge_dark);
            g.setColorAt(0.18, lerp_col(edge_dark, slit_mid, 0.75));
            g.setColorAt(0.55, slit_mid);
            g.setColorAt(0.84, lerp_col(gap_mix, edge_dark, 0.85));
            g.setColorAt(1.0, edge_dark);
            p.setBrush(g);
        } else {
            p.setBrush(QColor("#080E11"));
        }
        p.drawPath(model.center_seam_well->path);
        p.restore();
    }

    for (const auto* d : model.decals_left) {
        p.setPen(Qt::NoPen);
        p.setBrush(d->fill);
        p.drawPath(d->path);
    }
    for (const auto* d : model.decals_right) {
        p.setPen(Qt::NoPen);
        p.setBrush(d->fill);
        p.drawPath(d->path);
    }
    for (const auto* w : model.wheel_details) {
        p.setPen(Qt::NoPen);
        p.setBrush(w->fill);
        p.drawPath(w->path);
    }

    if (!include_lower_body_and_side_buttons) return;

    if (model.dpi_housing) {
        p.setPen(Qt::NoPen);
        p.setBrush(dpi_housing_col);
        p.drawPath(model.dpi_housing->path);
    }
    if (model.dpi_cap) {
        p.setPen(Qt::NoPen);
        p.setBrush(dpi_cap_col);
        p.drawPath(model.dpi_cap->path);
    }

    if (model.forward_base) {
        p.setPen(Qt::NoPen);
        p.setBrush(side_base_col);
        p.drawPath(model.forward_base->path);
    }
    if (model.forward_cap) {
        p.setPen(Qt::NoPen);
        p.setBrush(side_cap_col);
        p.drawPath(model.forward_cap->path);
    }
    if (model.back_base) {
        p.setPen(Qt::NoPen);
        p.setBrush(side_base_col);
        p.drawPath(model.back_base->path);
    }
    if (model.back_cap) {
        p.setPen(Qt::NoPen);
        p.setBrush(side_cap_col);
        p.drawPath(model.back_cap->path);
    }

    // Connection Status Indicator Logo: Green when connected, pure stealth Black when disconnected
    // (No inner triangle borders so no white/grey seams or corners appear on Black mice!)
    const QColor logo_col = logo_connected
                                ? QColor("#3DDC84")
                                : (finish == MouseFinish::Black ? QColor("#06070A") : QColor("#0A0C10"));
    for (const auto* lp : model.logo_parts) {
        p.setPen(Qt::NoPen);
        QColor c = logo_col;
        c.setAlphaF(logo_connected ? lp->fill_opacity : 1.0);
        p.setBrush(c);
        p.drawPath(lp->path);
    }
}

}  // namespace phantom_air::gui
