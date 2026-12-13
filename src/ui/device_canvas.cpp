#include "perry_ui/device_canvas.hpp"

#include <QEasingCurve>
#include <QFile>
#include <QFontMetrics>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QSvgRenderer>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "perry_ui/theme.hpp"

namespace perry::ui {

namespace {

QColor blend_colors(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor(static_cast<int>(std::llround(a.red() + (b.red() - a.red()) * t)),
                  static_cast<int>(std::llround(a.green() + (b.green() - a.green()) * t)),
                  static_cast<int>(std::llround(a.blue() + (b.blue() - a.blue()) * t)));
}

void resolve_effect_colors(const QString& pattern,
                           const QColor& primary,
                           const QVector<QColor>& palette,
                           double level_norm,
                           double phase_sec,
                           double flash_boost,
                           QColor& out_left,
                           QColor& out_right,
                           double& out_intensity) {
    if (pattern == "off" || level_norm <= 0.01) {
        out_left = QColor(0, 0, 0);
        out_right = QColor(0, 0, 0);
        out_intensity = 0.0;
        return;
    }

    double lvl = std::clamp(level_norm, 0.15, 1.0);
    if (pattern == "neon" || pattern == "wave") {
        int h1 = static_cast<int>(std::fmod(phase_sec * 78.0, 360.0));
        int h2 = static_cast<int>(std::fmod(phase_sec * 78.0 + 48.0, 360.0));
        out_left = QColor::fromHsv(h1, 235, 255);
        out_right = QColor::fromHsv(h2, 235, 255);
        out_intensity = lvl;
    } else if (pattern == "palette" && !palette.isEmpty()) {
        int n = palette.size();
        double step = phase_sec * 1.1;
        int i0 = static_cast<int>(std::floor(step)) % n;
        int i1 = (i0 + 1) % n;
        double frac = step - std::floor(step);
        out_left = blend_colors(palette[i0], palette[i1], frac);
        out_right = blend_colors(palette[(i0 + 1) % n], palette[(i1 + 1) % n], frac);
        out_intensity = lvl;
    } else if (pattern == "breathing") {
        double pulse = 0.22 + 0.78 * (0.5 + 0.5 * std::sin(phase_sec * 2.5));
        out_left = primary;
        out_right = primary;
        out_intensity = lvl * pulse;
    } else if (pattern == "reactive") {
        out_left = primary;
        out_right = primary;
        out_intensity = lvl * std::clamp(flash_boost, 0.15, 1.0);
    } else {
        out_left = primary;
        out_right = primary;
        out_intensity = lvl;
    }
}

void discover_led_elements(QSvgRenderer& svg,
                           QStringList& left_elems,
                           QStringList& right_elems,
                           QStringList& accent_elems) {
    left_elems.clear();
    right_elems.clear();
    accent_elems.clear();

    auto check_append = [&](const QString& id, QStringList& dst) {
        if (svg.elementExists(id)) dst.append(id);
    };
    for (int i = 0; i < 48; ++i) {
        QString num = QString("%1").arg(i, 2, 10, QChar('0'));
        check_append("hex-left-" + num, left_elems);
        check_append("hex-right-" + num, right_elems);
    }
    for (const char* lid : {"led-left", "led-zone-left", "led-zone-primary"}) {
        check_append(lid, left_elems);
    }
    for (const char* rid : {"led-right", "led-zone-right"}) {
        check_append(rid, right_elems);
    }
    for (const char* aid : {"wheel-rim-left", "wheel-rim-right", "led-wheel",
                            "led-zone-wheel", "led-zone-accent"}) {
        check_append(aid, accent_elems);
    }
}

void paint_single_tinted_element(QPainter& p,
                                 QSvgRenderer& svg,
                                 const QString& elem_id,
                                 const QRectF& svg_rect,
                                 const QRectF& view_box,
                                 const QColor& col,
                                 double intensity,
                                 bool additive) {
    if (intensity <= 0.01 || elem_id.isEmpty() || !svg.elementExists(elem_id)) return;
    QRectF br = svg.boundsOnElement(elem_id);
    if (!br.isValid() || br.isEmpty()) return;

    QRectF er(svg_rect.left() + ((br.x() - view_box.x()) / view_box.width()) * svg_rect.width(),
              svg_rect.top() + ((br.y() - view_box.y()) / view_box.height()) * svg_rect.height(),
              (br.width() / view_box.width()) * svg_rect.width(),
              (br.height() / view_box.height()) * svg_rect.height());

    const int pad = 2;
    const int iw = std::max(4, static_cast<int>(std::ceil(er.width())) + pad * 2);
    const int ih = std::max(4, static_cast<int>(std::ceil(er.height())) + pad * 2);
    if (iw > 2048 || ih > 2048) return;

    QImage img(iw, ih, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter tp(&img);
        tp.setRenderHint(QPainter::Antialiasing, true);
        svg.render(&tp, elem_id, QRectF(pad, pad, er.width(), er.height()));
        tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        QColor c = col;
        c.setAlpha(static_cast<int>(std::clamp(col.alpha() * intensity, 0.0, 255.0)));
        tp.fillRect(img.rect(), c);
    }

    p.save();
    if (additive) p.setCompositionMode(QPainter::CompositionMode_Plus);
    p.drawImage(QPointF(er.left() - pad, er.top() - pad), img);
    p.restore();
}

/// Renders an exact SVG silhouette outline + translucent tint without bounding-box rectangles.
void paint_svg_element_glow_highlight(QPainter& p,
                                      QSvgRenderer& svg,
                                      const QString& elem_id,
                                      const QRectF& svg_rect,
                                      const QRectF& view_box,
                                      const QColor& stroke_col,
                                      double weight) {
    if (weight <= 0.01 || elem_id.isEmpty() || !svg.elementExists(elem_id)) return;
    QRectF br = svg.boundsOnElement(elem_id);
    if (!br.isValid() || br.isEmpty()) return;

    QRectF er(svg_rect.left() + ((br.x() - view_box.x()) / view_box.width()) * svg_rect.width(),
              svg_rect.top() + ((br.y() - view_box.y()) / view_box.height()) * svg_rect.height(),
              (br.width() / view_box.width()) * svg_rect.width(),
              (br.height() / view_box.height()) * svg_rect.height());

    const int pad = 8;
    const int iw = std::max(8, static_cast<int>(std::ceil(er.width())) + pad * 2);
    const int ih = std::max(8, static_cast<int>(std::ceil(er.height())) + pad * 2);
    if (iw > 2048 || ih > 2048) return;

    QImage mask(iw, ih, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    {
        QPainter mp(&mask);
        mp.setRenderHint(QPainter::Antialiasing, true);
        svg.render(&mp, elem_id, QRectF(pad, pad, er.width(), er.height()));
    }

    QImage silhouette = mask;
    {
        QPainter sp(&silhouette);
        sp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        QColor solid = stroke_col;
        solid.setAlpha(static_cast<int>(std::clamp(235.0 * weight, 0.0, 255.0)));
        sp.fillRect(silhouette.rect(), solid);
    }

    QImage halo(iw, ih, QImage::Format_ARGB32_Premultiplied);
    halo.fill(Qt::transparent);
    {
        QPainter hp(&halo);
        hp.setRenderHint(QPainter::Antialiasing, true);
        static constexpr std::array<QPointF, 8> kDirs = {{
            {-2.2, 0.0}, {2.2, 0.0}, {0.0, -2.2}, {0.0, 2.2},
            {-1.6, -1.6}, {1.6, -1.6}, {-1.6, 1.6}, {1.6, 1.6},
        }};
        for (const auto& d : kDirs) hp.drawImage(d, silhouette);
        // Carve interior back out slightly so perimeter stroke reads razor-sharp
        hp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        hp.drawImage(QPointF(0, 0), mask);
    }

    QImage fill_tint = mask;
    {
        QPainter fp(&fill_tint);
        fp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        QColor fc = stroke_col;
        fc.setAlpha(static_cast<int>(std::clamp(64.0 * weight, 0.0, 255.0)));
        fp.fillRect(fill_tint.rect(), fc);
    }

    QPointF dst_tl(er.left() - pad, er.top() - pad);
    p.drawImage(dst_tl, fill_tint);
    p.drawImage(dst_tl, halo);
}

void paint_tinted_chassis_excluding_plates(QPainter& p,
                                         QSvgRenderer& svg,
                                         const QRectF& svg_rect,
                                         const QRectF& view_box,
                                         const QColor& col) {
    if (!svg.elementExists("chassis")) return;
    const QRectF br = svg.boundsOnElement("chassis");
    if (!br.isValid() || br.isEmpty()) return;

    QRectF er(svg_rect.left() + ((br.x() - view_box.x()) / view_box.width()) * svg_rect.width(),
              svg_rect.top() + ((br.y() - view_box.y()) / view_box.height()) * svg_rect.height(),
              (br.width() / view_box.width()) * svg_rect.width(),
              (br.height() / view_box.height()) * svg_rect.height());

    const int pad = 2;
    const int iw = std::max(4, static_cast<int>(std::ceil(er.width())) + pad * 2);
    const int ih = std::max(4, static_cast<int>(std::ceil(er.height())) + pad * 2);
    if (iw > 2048 || ih > 2048) return;

    QImage img(iw, ih, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter tp(&img);
        tp.setRenderHint(QPainter::Antialiasing, true);
        svg.render(&tp, "chassis", QRectF(pad, pad, er.width(), er.height()));

        // Carve out upper smoked plate & wheel assembly so lower body tint never leaks onto them
        tp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        for (const char* exc : {"plate-left", "plate-right", "rim-left", "rim-right",
                                "center-seam-well", "wheel-rim-left", "wheel-rim-right",
                                "wheel-tread", "dpi-housing"}) {
            if (!svg.elementExists(exc)) continue;
            const QRectF eb = svg.boundsOnElement(exc);
            QRectF exc_r(pad + ((eb.x() - br.x()) / std::max(1.0, br.width())) * er.width(),
                         pad + ((eb.y() - br.y()) / std::max(1.0, br.height())) * er.height(),
                         (eb.width() / std::max(1.0, br.width())) * er.width(),
                         (eb.height() / std::max(1.0, br.height())) * er.height());
            svg.render(&tp, exc, exc_r);
        }

        tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tp.fillRect(img.rect(), col);
    }

    p.drawImage(QPointF(er.left() - pad, er.top() - pad), img);
}

void paint_shell_finish_tint(QPainter& p,
                             QSvgRenderer& svg,
                             const QString& finish,
                             const QRectF& svg_rect,
                             const QRectF& view_box) {
    if (finish == "red") {
        paint_tinted_chassis_excluding_plates(p, svg, svg_rect, view_box, QColor(220, 26, 40, 236));
        for (const char* bid : {"trim-left", "trim-right", "forward-base", "back-base"}) {
            paint_single_tinted_element(p, svg, bid, svg_rect, view_box,
                                        QColor(175, 16, 28, 240), 1.0, false);
        }
        for (const char* cid : {"forward-cap", "back-cap", "dpi-cap"}) {
            paint_single_tinted_element(p, svg, cid, svg_rect, view_box,
                                        QColor(228, 30, 44, 242), 1.0, false);
        }
    } else if (finish == "black") {
        // Matte graphite/charcoal shell matching reference product image while keeping black wolf distinct
        paint_tinted_chassis_excluding_plates(p, svg, svg_rect, view_box, QColor(34, 36, 41, 244));
        for (const char* bid : {"trim-left", "trim-right", "forward-base", "back-base"}) {
            paint_single_tinted_element(p, svg, bid, svg_rect, view_box,
                                        QColor(22, 24, 28, 244), 1.0, false);
        }
        for (const char* cid : {"forward-cap", "back-cap", "dpi-cap"}) {
            paint_single_tinted_element(p, svg, cid, svg_rect, view_box,
                                        QColor(70, 73, 80, 242), 1.0, false);
        }
    }

    // Wolf emblem remains solid black across White, Red, and Black variants at all times
    for (int i = 0; i < 16; ++i) {
        const QString lid = QString("logo-%1").arg(i, 2, 10, QChar('0'));
        if (!svg.elementExists(lid)) break;
        paint_single_tinted_element(p, svg, lid, svg_rect, view_box,
                                    QColor(6, 7, 9, 255), 1.0, false);
    }
}

void paint_diffused_chamber_glow(QPainter& p,
                                 QSvgRenderer& svg,
                                 const QStringList& left_elems,
                                 const QStringList& right_elems,
                                 const QStringList& accent_elems,
                                 const QRectF& svg_rect,
                                 const QRectF& view_box,
                                 const QColor& left_col,
                                 const QColor& right_col,
                                 double intensity) {
    if (intensity <= 0.01) return;

    auto map_vb_pt = [&](const QPointF& pt) -> QPointF {
        return QPointF(svg_rect.left() + ((pt.x() - view_box.x()) / std::max(1.0, view_box.width())) *
                                             svg_rect.width(),
                       svg_rect.top() + ((pt.y() - view_box.y()) / std::max(1.0, view_box.height())) *
                                            svg_rect.height());
    };
    auto map_vb_rect = [&](const QRectF& r) -> QRectF {
        return QRectF(svg_rect.left() + ((r.x() - view_box.x()) / std::max(1.0, view_box.width())) *
                                            svg_rect.width(),
                      svg_rect.top() + ((r.y() - view_box.y()) / std::max(1.0, view_box.height())) *
                                           svg_rect.height(),
                      (r.width() / std::max(1.0, view_box.width())) * svg_rect.width(),
                      (r.height() / std::max(1.0, view_box.height())) * svg_rect.height());
    };

    const bool has_plates = svg.elementExists("plate-left") && svg.elementExists("plate-right");
    if (has_plates) {
        const QRectF pl = svg.boundsOnElement("plate-left");
        const QRectF pr = svg.boundsOnElement("plate-right");

        // Two localized LED bulb hotspots flanking the upper scroll wheel (per hardware photo)
        const QPointF bulb_l(pl.left() + 0.65 * pl.width(), pl.top() + 0.315 * pl.height());
        const QPointF bulb_r(pr.left() + 0.35 * pr.width(), pr.top() + 0.315 * pr.height());

        auto paint_plate_bloom = [&](const char* plate_id, const QRectF& plate_vb,
                                     const QPointF& bulb_vb, const QColor& col) {
            const QRectF er = map_vb_rect(plate_vb);
            const int iw = std::max(8, static_cast<int>(std::ceil(er.width())));
            const int ih = std::max(8, static_cast<int>(std::ceil(er.height())));
            if (iw > 2048 || ih > 2048) return;

            QImage bloom(iw, ih, QImage::Format_ARGB32_Premultiplied);
            bloom.fill(Qt::transparent);
            {
                QPainter bp(&bloom);
                bp.setRenderHint(QPainter::Antialiasing, true);
                const QPointF b_px = map_vb_pt(bulb_vb) - er.topLeft();
                const double rad = std::max(18.0, er.width() * 0.64);
                QRadialGradient rg(b_px, rad);
                QColor core = blend_colors(col, QColor(255, 255, 246), 0.48);
                core.setAlpha(static_cast<int>(std::clamp(185.0 * intensity, 0.0, 255.0)));
                QColor mid = col;
                mid.setAlpha(static_cast<int>(std::clamp(120.0 * intensity, 0.0, 255.0)));
                QColor outer = col;
                outer.setAlpha(static_cast<int>(std::clamp(38.0 * intensity, 0.0, 255.0)));
                rg.setColorAt(0.0, core);
                rg.setColorAt(0.40, mid);
                rg.setColorAt(0.76, outer);
                rg.setColorAt(1.0, QColor(0, 0, 0, 0));
                bp.setPen(Qt::NoPen);
                bp.setBrush(rg);
                bp.drawRect(bloom.rect());

                // Sharp PCB/switch housing cutoff right beneath upper diffuser chambers
                QLinearGradient cut(0, 0, 0, ih);
                cut.setColorAt(0.0, QColor(255, 255, 255, 255));
                cut.setColorAt(0.43, QColor(255, 255, 255, 255));
                cut.setColorAt(0.49, QColor(255, 255, 255, 56));
                cut.setColorAt(0.72, QColor(255, 255, 255, 0));
                cut.setColorAt(1.0, QColor(255, 255, 255, 0));
                bp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                bp.fillRect(bloom.rect(), cut);
            }

            QImage mask(iw, ih, QImage::Format_ARGB32_Premultiplied);
            mask.fill(Qt::transparent);
            {
                QPainter mp(&mask);
                mp.setRenderHint(QPainter::Antialiasing, true);
                svg.render(&mp, plate_id, QRectF(0, 0, er.width(), er.height()));
            }
            {
                QPainter fp(&bloom);
                fp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                fp.drawImage(0, 0, mask);
            }

            p.save();
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            p.drawImage(er.topLeft(), bloom);
            p.restore();
        };

        auto optical_weight = [&](const QPointF& pt, const QRectF& plate, const QPointF& bulb) -> double {
            const double dx = pt.x() - bulb.x();
            const double dy = pt.y() - bulb.y();
            const double rad = std::max(1.0, plate.width() * 0.62);
            const double dist = std::hypot(dx, dy * 1.04);
            const double radial = std::exp(-std::pow(dist / (rad * 0.64), 2.0) * 1.50);

            const double ry = (pt.y() - plate.top()) / std::max(1.0, plate.height());
            const double lat = std::abs(dx) / std::max(1.0, plate.width() * 0.30);
            const double shadow_start = 0.435 + 0.048 * std::clamp(lat, 0.0, 1.3);
            double occl = 1.0;
            if (ry > shadow_start) {
                if (ry < shadow_start + 0.055) {
                    const double t = (ry - shadow_start) / 0.055;
                    occl = 1.0 - t * 0.78;
                } else {
                    const double t = std::clamp((ry - (shadow_start + 0.055)) / 0.24, 0.0, 1.0);
                    occl = 0.22 * (1.0 - t);
                }
            }
            return std::clamp(radial * occl * 1.32, 0.0, 1.0);
        };

        auto paint_hex_side = [&](const QStringList& elems, const QRectF& plate,
                                  const QPointF& bulb, const QColor& col) {
            for (const QString& id : elems) {
                const QRectF br = svg.boundsOnElement(id);
                if (!br.isValid()) continue;
                const double w = optical_weight(br.center(), plate, bulb);
                if (w <= 0.02) continue;
                QColor hc = blend_colors(col, QColor(255, 255, 248),
                                         std::clamp((w - 0.58) * 1.15, 0.0, 0.55));
                hc.setAlpha(245);
                paint_single_tinted_element(p, svg, id, svg_rect, view_box, hc, w * intensity, true);
            }
        };

        paint_plate_bloom("plate-left", pl, bulb_l, left_col);
        paint_plate_bloom("plate-right", pr, bulb_r, right_col);
        paint_hex_side(left_elems, pl, bulb_l, left_col);
        paint_hex_side(right_elems, pr, bulb_r, right_col);

        // Scroll wheel rim diffuser glow
        if (svg.elementExists("wheel-rim-left")) {
            QColor wc = blend_colors(left_col, QColor(255, 255, 245), 0.30);
            wc.setAlpha(245);
            paint_single_tinted_element(p, svg, "wheel-rim-left", svg_rect, view_box, wc,
                                        intensity * 0.96, true);
        }
        if (svg.elementExists("wheel-rim-right")) {
            QColor wc = blend_colors(right_col, QColor(255, 255, 245), 0.30);
            wc.setAlpha(245);
            paint_single_tinted_element(p, svg, "wheel-rim-right", svg_rect, view_box, wc,
                                        intensity * 0.96, true);
        }

        // Narrow front center seam slit strictly in front of scroll wheel (keeping rubber wheel dark)
        if (svg.elementExists("center-seam-well") && svg.elementExists("wheel-tread")) {
            const QRectF seam_vb = svg.boundsOnElement("center-seam-well");
            const QRectF wheel_vb = svg.boundsOnElement("wheel-tread");
            const QRectF upper_clip = map_vb_rect(
                QRectF(seam_vb.center().x() - 6.0, seam_vb.top() - 1.0, 12.0,
                       std::max(6.0, wheel_vb.top() - seam_vb.top() + 2.0)));
            QColor sc = blend_colors(blend_colors(left_col, right_col, 0.5),
                                     QColor(255, 255, 245), 0.28);
            sc.setAlpha(225);
            p.save();
            p.setClipRect(upper_clip, Qt::IntersectClip);
            paint_single_tinted_element(p, svg, "center-seam-well", svg_rect, view_box, sc,
                                        intensity * 0.82, true);
            p.restore();
        }
        return;
    }

    // Generic device SVG fallback (keyboards, gamepads, alternate mouse SVGs)
    for (const QString& id : left_elems) {
        paint_single_tinted_element(p, svg, id, svg_rect, view_box, left_col, intensity, true);
    }
    for (const QString& id : right_elems) {
        paint_single_tinted_element(p, svg, id, svg_rect, view_box, right_col, intensity, true);
    }
    const QColor mid_col = blend_colors(left_col, right_col, 0.5);
    for (const QString& id : accent_elems) {
        paint_single_tinted_element(p, svg, id, svg_rect, view_box, mid_col, intensity, true);
    }
}

}  // namespace

DeviceCanvasWidget::DeviceCanvasWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(280, 280);

    sel_anim_ = new QVariantAnimation(this);
    sel_anim_->setDuration(175);
    sel_anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(sel_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        selection_progress_ = val.toDouble();
        update();
    });
}

DeviceCanvasWidget::~DeviceCanvasWidget() = default;

void DeviceCanvasWidget::set_mode(CanvasMode mode) {
    mode_ = mode;
    if (mode_ == CanvasMode::ThumbnailOnly) {
        setMinimumSize(80, 80);
    } else {
        setMinimumSize(280, 280);
    }
    update();
}

void DeviceCanvasWidget::set_category(perry::sdk::DeviceCategory cat) {
    category_ = cat;
    update();
}

void DeviceCanvasWidget::set_svg_file(const QString& svg_path) {
    if (svg_path_ == svg_path && svg_) return;
    svg_path_ = svg_path;
    svg_.reset();
    element_norm_rects_.clear();
    led_left_elems_.clear();
    led_right_elems_.clear();
    led_accent_elems_.clear();

    if (!svg_path_.isEmpty() && QFile::exists(svg_path_)) {
        auto renderer = std::make_unique<QSvgRenderer>(svg_path_);
        if (renderer->isValid()) {
            svg_ = std::move(renderer);
            recompute_svg_elements();
        }
    }
    update();
}

void DeviceCanvasWidget::set_shell_finish(const QString& finish_id) {
    if (shell_finish_ == finish_id) return;
    shell_finish_ = finish_id.isEmpty() ? "white" : finish_id;
    update();
}

void DeviceCanvasWidget::set_animations_enabled(bool enabled) {
    animations_enabled_ = enabled;
    if (!enabled && sel_anim_->state() == QAbstractAnimation::Running) {
        sel_anim_->stop();
        selection_progress_ = 1.0;
        prev_selected_id_.clear();
        update();
    }
}

void DeviceCanvasWidget::set_controls(const std::vector<perry::sdk::ControlInputSpec>& inputs,
                                      const std::vector<perry::sdk::ControlBindingState>& bindings) {
    inputs_ = inputs;
    bindings_ = bindings;
    recompute_svg_elements();
    update();
}

void DeviceCanvasWidget::set_selected_control(const QString& control_id) {
    if (selected_id_ == control_id) return;
    prev_selected_id_ = selected_id_;
    selected_id_ = control_id;
    if (!animations_enabled_ || !isVisible()) {
        sel_anim_->stop();
        selection_progress_ = 1.0;
        prev_selected_id_.clear();
        update();
        return;
    }
    selection_progress_ = 0.0;
    sel_anim_->stop();
    sel_anim_->setStartValue(0.0);
    sel_anim_->setEndValue(1.0);
    sel_anim_->start();
}

void DeviceCanvasWidget::set_reactive_mask(std::uint32_t mask, bool interactive) {
    reactive_mask_ = static_cast<int>(mask);
    reactive_interactive_ = interactive;
    update();
}

void DeviceCanvasWidget::set_lighting_preview(const QColor& primary,
                                              const QVector<QColor>& palette,
                                              const QString& effect_pattern,
                                              double level_norm,
                                              double phase_sec) {
    light_primary_ = primary;
    light_palette_ = palette;
    effect_pattern_ = effect_pattern;
    light_level_norm_ = std::clamp(level_norm, 0.0, 1.0);
    light_phase_ = phase_sec;
    if (flash_boost_ > 0.01) flash_boost_ = std::max(0.0, flash_boost_ - 0.08);
    update();
}

void DeviceCanvasWidget::set_connected(bool connected) {
    connected_ = connected;
    update();
}

void DeviceCanvasWidget::trigger_flash() {
    flash_boost_ = 1.0;
    update();
}

void DeviceCanvasWidget::recompute_svg_elements() {
    element_norm_rects_.clear();
    led_left_elems_.clear();
    led_right_elems_.clear();
    led_accent_elems_.clear();
    if (!svg_ || !svg_->isValid()) return;

    discover_led_elements(*svg_, led_left_elems_, led_right_elems_, led_accent_elems_);

    QRectF vb = svg_->viewBoxF();
    if (!vb.isValid() || vb.width() <= 0 || vb.height() <= 0) {
        QSize def_sz = svg_->defaultSize();
        vb = QRectF(0, 0, std::max(1, def_sz.width()), std::max(1, def_sz.height()));
    }
    for (const auto& inp : inputs_) {
        if (inp.svg_element_id.empty()) continue;
        QString eid = QString::fromStdString(inp.svg_element_id);
        if (svg_->elementExists(eid)) {
            QRectF br = svg_->boundsOnElement(eid);
            element_norm_rects_[eid] = QRectF((br.x() - vb.x()) / vb.width(),
                                              (br.y() - vb.y()) / vb.height(),
                                              br.width() / vb.width(),
                                              br.height() / vb.height());
        }
    }
}

QRectF DeviceCanvasWidget::fitted_svg_rect() const {
    const bool has_callouts =
        (mode_ == CanvasMode::Controls ||
         (mode_ == CanvasMode::LightingPreview && reactive_interactive_)) &&
        !inputs_.empty();

    const int h_reserve = has_callouts ? std::clamp(static_cast<int>(width() * 0.22), 108, 152) : 14;
    const QRectF area(h_reserve, 14, std::max(80, width() - 2 * h_reserve),
                      std::max(120, height() - 28));

    QSizeF base(300, 440);
    if (svg_ && svg_->isValid()) {
        QRectF vb = svg_->viewBoxF();
        if (vb.width() > 1 && vb.height() > 1) base = vb.size();
    } else if (category_ == perry::sdk::DeviceCategory::Keyboard ||
               category_ == perry::sdk::DeviceCategory::Gamepad) {
        base = QSizeF(480, 260);
    }

    const double scale = std::min(area.width() / base.width(), area.height() / base.height());
    const double dw = base.width() * scale;
    const double dh = base.height() * scale;
    return QRectF(area.center().x() - dw / 2.0, area.center().y() - dh / 2.0, dw, dh);
}

std::vector<DeviceCanvasWidget::LayoutCallout>
DeviceCanvasWidget::compute_collision_free_callouts(const QRectF& svg_rect) const {
    std::vector<LayoutCallout> out;
    if (inputs_.empty()) return out;

    const bool narrow = width() < 540;
    const double left_avail = std::max(98.0, svg_rect.left() - 22.0);
    const double right_avail = std::max(98.0, width() - svg_rect.right() - 22.0);
    const double pill_w_l = narrow ? std::min(106.0, left_avail) : std::clamp(left_avail, 118.0, 148.0);
    const double pill_w_r = narrow ? std::min(106.0, right_avail) : std::clamp(right_avail, 118.0, 148.0);
    const double pill_h = narrow ? 38.0 : 44.0;
    const double min_gap = 10.0;

    std::vector<LayoutCallout> left_list;
    std::vector<LayoutCallout> right_list;

    for (int i = 0; i < static_cast<int>(inputs_.size()); ++i) {
        const auto& inp = inputs_[static_cast<std::size_t>(i)];
        LayoutCallout lc;
        lc.index = i;
        lc.control_id = QString::fromStdString(inp.id);
        lc.label = QString::fromStdString(inp.label);
        lc.programmable = inp.programmable;

        for (const auto& b : bindings_) {
            if (b.control_id == inp.id) {
                lc.badge = QString::fromStdString(b.label);
                break;
            }
        }
        if (lc.badge.isEmpty()) lc.badge = inp.programmable ? "Default" : "Fixed";

        // Leader line anchors accurately at explicit module anchor coordinates;
        // click detection covers both pill_rect and exact SVG element hit_zone.
        lc.device_anchor = QPointF(svg_rect.left() + inp.anchor_x * svg_rect.width(),
                                   svg_rect.top() + inp.anchor_y * svg_rect.height());

        QString eid = QString::fromStdString(inp.svg_element_id);
        if (!eid.isEmpty() && element_norm_rects_.contains(eid)) {
            QRectF nr = element_norm_rects_[eid];
            lc.hit_zone = QRectF(svg_rect.left() + nr.x() * svg_rect.width(),
                                 svg_rect.top() + nr.y() * svg_rect.height(),
                                 nr.width() * svg_rect.width(),
                                 nr.height() * svg_rect.height());
        } else {
            lc.hit_zone = QRectF(lc.device_anchor.x() - 18, lc.device_anchor.y() - 18, 36, 36);
        }

        lc.on_left = (inp.anchor_x < 0.48);
        const double pw = lc.on_left ? pill_w_l : pill_w_r;
        double px = lc.on_left ? std::max(8.0, svg_rect.left() - pw - 14.0)
                               : std::min(width() - pw - 8.0, svg_rect.right() + 14.0);
        double py = std::clamp(lc.device_anchor.y() - pill_h / 2.0, 10.0,
                               std::max(10.0, height() - pill_h - 10.0));
        lc.pill_rect = QRectF(px, py, pw, pill_h);

        if (lc.on_left) left_list.push_back(std::move(lc));
        else right_list.push_back(std::move(lc));
    }

    auto resolve_side = [&](std::vector<LayoutCallout>& side) {
        std::sort(side.begin(), side.end(), [](const LayoutCallout& a, const LayoutCallout& b) {
            return a.pill_rect.top() < b.pill_rect.top();
        });
        for (std::size_t i = 1; i < side.size(); ++i) {
            double min_top = side[i - 1].pill_rect.bottom() + min_gap;
            if (side[i].pill_rect.top() < min_top) {
                side[i].pill_rect.moveTop(min_top);
            }
        }
        if (!side.empty() && side.back().pill_rect.bottom() > height() - 10.0) {
            side.back().pill_rect.moveBottom(height() - 10.0);
            for (int i = static_cast<int>(side.size()) - 2; i >= 0; --i) {
                double max_bot = side[static_cast<std::size_t>(i) + 1].pill_rect.top() - min_gap;
                if (side[static_cast<std::size_t>(i)].pill_rect.bottom() > max_bot) {
                    side[static_cast<std::size_t>(i)].pill_rect.moveBottom(max_bot);
                }
            }
        }
    };

    resolve_side(left_list);
    resolve_side(right_list);
    out.insert(out.end(), left_list.begin(), left_list.end());
    out.insert(out.end(), right_list.begin(), right_list.end());
    return out;
}

QRectF DeviceCanvasWidget::control_screen_rect(const QString& control_id) const {
    QRectF sr = fitted_svg_rect();
    for (const auto& lc : compute_collision_free_callouts(sr)) {
        if (lc.control_id == control_id) return lc.pill_rect;
    }
    return sr;
}

void DeviceCanvasWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();
    const QRectF sr = fitted_svg_rect();

    QColor glow_left = light_primary_;
    QColor glow_right = light_primary_;
    double glow_intensity = 0.0;
    if (mode_ == CanvasMode::LightingPreview) {
        resolve_effect_colors(effect_pattern_, light_primary_, light_palette_, light_level_norm_,
                              light_phase_, flash_boost_, glow_left, glow_right, glow_intensity);
    } else if (mode_ == CanvasMode::Controls) {
        glow_left = light_primary_;
        glow_right = light_primary_;
        glow_intensity = (effect_pattern_ == "off") ? 0.0 : 0.72;
    }

    if (svg_ && svg_->isValid()) {
        QRectF vb = svg_->viewBoxF();
        if (!vb.isValid() || vb.width() <= 0 || vb.height() <= 0) {
            vb = QRectF(0, 0, std::max(1, svg_->defaultSize().width()),
                        std::max(1, svg_->defaultSize().height()));
        }

        // 1. Base layered SVG + shell finish tint (White / Red / Black; logo always black)
        svg_->render(&p, sr);
        paint_shell_finish_tint(p, *svg_, shell_finish_, sr, vb);

        // 2. Chamber / honeycomb / wheel LED diffuser glow (no under-mouse aura)
        paint_diffused_chamber_glow(p, *svg_, led_left_elems_, led_right_elems_, led_accent_elems_,
                                    sr, vb, glow_left, glow_right, glow_intensity);

        // 3. True SVG-shape tapped & hover highlights with animated cross-fade
        for (const auto& inp : inputs_) {
            QString cid = QString::fromStdString(inp.id);
            QString eid = QString::fromStdString(inp.svg_element_id);
            if (eid.isEmpty()) continue;

            double weight = 0.0;
            if (cid == selected_id_) weight = selection_progress_;
            else if (cid == prev_selected_id_ && !prev_selected_id_.isEmpty()) {
                weight = std::max(weight, 1.0 - selection_progress_);
            }
            if (cid == hovered_id_ && cid != selected_id_) {
                weight = std::max(weight, 0.45);
            }
            if (weight > 0.01) {
                paint_svg_element_glow_highlight(p, *svg_, eid, sr, vb, pal.primary, weight);
            }
        }
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.surface_low);
        p.drawRoundedRect(sr, 18, 18);

        if (mode_ != CanvasMode::ThumbnailOnly) {
            p.setPen(pal.text_muted);
            QFont f = font();
            f.setPointSize(11);
            p.setFont(f);
            p.drawText(sr, Qt::AlignCenter,
                       QString("%1 Model Space\n(No illustration assigned yet)")
                           .arg(QString::fromUtf8(
                               perry::sdk::device_category_label(category_).data())));
        }
    }

    if (mode_ == CanvasMode::ThumbnailOnly) return;

    // 4. Material 3 Expressive Callout Pills & Elbow Leader Lines (borderless tonal elevation)
    if (mode_ == CanvasMode::Controls ||
        (mode_ == CanvasMode::LightingPreview && reactive_interactive_)) {
        const auto callouts = compute_collision_free_callouts(sr);
        for (const auto& lc : callouts) {
            double sel_w = 0.0;
            if (lc.control_id == selected_id_) sel_w = selection_progress_;
            else if (lc.control_id == prev_selected_id_ && !prev_selected_id_.isEmpty()) {
                sel_w = 1.0 - selection_progress_;
            }
            const bool hov = (lc.control_id == hovered_id_);
            const bool react_on = (reactive_mask_ & (1 << lc.index)) != 0;

            QPointF port = lc.on_left ? QPointF(lc.pill_rect.right(), lc.pill_rect.center().y())
                                      : QPointF(lc.pill_rect.left(), lc.pill_rect.center().y());

            // Elbow connector
            double dy = std::abs(port.y() - lc.device_anchor.y());
            double dir_x = lc.on_left ? -1.0 : 1.0;
            double elbow_dx = std::clamp(dy * 0.65, 8.0, std::abs(port.x() - lc.device_anchor.x()) * 0.5);
            QPointF elbow(lc.device_anchor.x() + dir_x * elbow_dx, port.y());

            QPainterPath leader;
            leader.moveTo(lc.device_anchor);
            if (dy > 4.0) leader.lineTo(elbow);
            leader.lineTo(port);

            const double lw_t = (mode_ == CanvasMode::LightingPreview && reactive_interactive_)
                                    ? (react_on ? 0.85 : 0.15)
                                    : sel_w;
            QColor line_col = blend_colors(pal.surface_highest, pal.primary, std::max(lw_t, hov ? 0.55 : 0.0));
            line_col.setAlpha(static_cast<int>(165 + 90 * std::max(lw_t, hov ? 0.45 : 0.0)));
            p.setPen(QPen(line_col, 1.35 + 0.75 * lw_t, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(leader);

            p.setPen(Qt::NoPen);
            p.setBrush(line_col);
            p.drawEllipse(lc.device_anchor, 2.6 + 1.1 * lw_t, 2.6 + 1.1 * lw_t);

            QColor base_bg = hov ? pal.surface_highest : pal.surface_high;
            QColor card_bg = (mode_ == CanvasMode::LightingPreview && reactive_interactive_)
                                 ? (react_on ? blend_colors(base_bg, pal.primary_container, 0.85) : base_bg)
                                 : blend_colors(base_bg, pal.primary_container, sel_w);
            p.setBrush(card_bg);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(lc.pill_rect, 14.0, 14.0);

            const Qt::Alignment align = lc.on_left ? Qt::AlignLeft : Qt::AlignRight;
            QRectF txt_rect = lc.pill_rect.adjusted(10, 4, -10, -4);
            QFont tf = font();
            tf.setPointSize(9);
            tf.setWeight((sel_w > 0.4) ? QFont::Bold : QFont::DemiBold);
            p.setFont(tf);
            p.setPen(blend_colors(pal.text, pal.on_primary_container, sel_w * 0.85));
            p.drawText(txt_rect.adjusted(0, 0, 0, -txt_rect.height() / 2.0), align | Qt::AlignVCenter,
                       fontMetrics().elidedText(lc.label, Qt::ElideRight,
                                                static_cast<int>(txt_rect.width())));

            tf.setWeight(QFont::Normal);
            p.setFont(tf);
            if (mode_ == CanvasMode::LightingPreview && reactive_interactive_) {
                p.setPen(react_on ? pal.success : pal.text_muted);
                p.drawText(txt_rect.adjusted(0, txt_rect.height() / 2.0, 0, 0),
                           align | Qt::AlignVCenter, react_on ? "Flash On" : "Muted");
            } else {
                p.setPen(blend_colors(pal.text_muted, pal.primary, sel_w * 0.7));
                p.drawText(txt_rect.adjusted(0, txt_rect.height() / 2.0, 0, 0),
                           align | Qt::AlignVCenter,
                           fontMetrics().elidedText(lc.badge, Qt::ElideRight,
                                                    static_cast<int>(txt_rect.width())));
            }
        }
    }
}

void DeviceCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    QString next_hover;
    if (mode_ == CanvasMode::Controls ||
        (mode_ == CanvasMode::LightingPreview && reactive_interactive_)) {
        const auto callouts = compute_collision_free_callouts(fitted_svg_rect());
        for (const auto& lc : callouts) {
            if (lc.pill_rect.contains(event->position()) ||
                lc.hit_zone.adjusted(-6, -6, 6, 6).contains(event->position())) {
                next_hover = lc.control_id;
                break;
            }
        }
    }
    if (next_hover != hovered_id_) {
        hovered_id_ = next_hover;
        setCursor(hovered_id_.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
        update();
    }
}

void DeviceCanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    if (mode_ == CanvasMode::Controls ||
        (mode_ == CanvasMode::LightingPreview && reactive_interactive_)) {
        const auto callouts = compute_collision_free_callouts(fitted_svg_rect());
        for (const auto& lc : callouts) {
            if (lc.pill_rect.contains(event->position()) ||
                lc.hit_zone.adjusted(-6, -6, 6, 6).contains(event->position())) {
                if (mode_ == CanvasMode::LightingPreview && reactive_interactive_) {
                    emit reactive_toggled(lc.index);
                } else {
                    set_selected_control(lc.control_id);
                    emit control_clicked(lc.control_id);
                }
                return;
            }
        }
    }
    if (!selected_id_.isEmpty()) {
        set_selected_control(QString());
    }
    emit background_clicked();
}

void DeviceCanvasWidget::leaveEvent(QEvent*) {
    if (!hovered_id_.isEmpty()) {
        hovered_id_.clear();
        setCursor(Qt::ArrowCursor);
        update();
    }
}

// ---------------------------------------------------------------------------
// EffectPreviewCard — Square miniature card (with restored extra SVG elements)
// ---------------------------------------------------------------------------

EffectPreviewCard::EffectPreviewCard(const perry::sdk::LightingEffectSpec& effect, QWidget* parent)
    : QWidget(parent), effect_(effect) {
    setFixedSize(108, 108);  // Strictly square borderless M3 card
    setCursor(Qt::PointingHandCursor);
}

EffectPreviewCard::~EffectPreviewCard() = default;

void EffectPreviewCard::set_svg_path(const QString& svg_path,
                                     const std::vector<std::string>& extra_elements) {
    svg_.reset();
    extra_elements_ = extra_elements;
    if (!svg_path.isEmpty() && QFile::exists(svg_path)) {
        auto r = std::make_unique<QSvgRenderer>(svg_path);
        if (r->isValid()) svg_ = std::move(r);
    }
    update();
}

void EffectPreviewCard::set_shell_finish(const QString& finish_id) {
    QString next = finish_id.isEmpty() ? "white" : finish_id;
    if (shell_finish_ == next) return;
    shell_finish_ = next;
    update();
}

void EffectPreviewCard::set_selected(bool selected) {
    selected_ = selected;
    update();
}

void EffectPreviewCard::set_preview_colors(const QColor& primary, const QVector<QColor>& palette) {
    primary_ = primary;
    palette_ = palette;
    update();
}

void EffectPreviewCard::advance_frame(double elapsed_sec) {
    elapsed_ = elapsed_sec;
    update();
}

void EffectPreviewCard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
}

void EffectPreviewCard::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) emit clicked(effect_.id);
}

void EffectPreviewCard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    // Pure borderless M3 tonal square container
    const QRectF card = rect().adjusted(1, 1, -1, -1);
    p.setPen(Qt::NoPen);
    p.setBrush(selected_ ? pal.primary_container : pal.surface_high);
    p.drawRoundedRect(card, 16, 16);

    const QRectF stage(card.left() + 8, card.top() + 8, card.width() - 16, card.height() - 34);
    p.setBrush(selected_ ? blend_colors(pal.primary_container, pal.surface_low, 0.45) : pal.surface_low);
    p.drawRoundedRect(stage, 12, 12);

    QColor c_left, c_right;
    double intensity = 0.0;
    resolve_effect_colors(QString::fromStdString(effect_.preview_pattern), primary_, palette_, 1.0,
                          elapsed_, 0.9, c_left, c_right, intensity);

    if (svg_ && svg_->isValid()) {
        QRectF vb = svg_->viewBoxF();
        if (!vb.isValid() || vb.width() <= 0 || vb.height() <= 0) {
            vb = QRectF(0, 0, std::max(1, svg_->defaultSize().width()),
                        std::max(1, svg_->defaultSize().height()));
        }

        // Crop vertical mouse illustrations cleanly to top half (honeycomb plates + scroll wheel + DPI)
        QRectF crop_vb = vb;
        if (vb.height() > vb.width() * 1.4) {
            double crop_h = vb.height() * 0.46;
            if (svg_->elementExists("plate-left") && svg_->elementExists("plate-right")) {
                QRectF plates =
                    svg_->boundsOnElement("plate-left").united(svg_->boundsOnElement("plate-right"));
                if (svg_->elementExists("dpi-cap")) {
                    plates = plates.united(svg_->boundsOnElement("dpi-cap"));
                }
                crop_h = std::max(crop_h, plates.bottom() - vb.top() + vb.height() * 0.032);
                crop_h = std::min(crop_h, vb.height() * 0.50);
            }
            crop_vb = QRectF(vb.left() + vb.width() * 0.03, vb.top() + vb.height() * 0.015,
                             vb.width() * 0.94, crop_h);
        }

        const QRectF draw_area = stage.adjusted(4, 3, -4, -3);
        const double scale = std::min(draw_area.width() / std::max(1.0, crop_vb.width()),
                                      draw_area.height() / std::max(1.0, crop_vb.height()));
        const QRectF crop_target(draw_area.center().x() - crop_vb.width() * scale / 2.0,
                                 draw_area.center().y() - crop_vb.height() * scale / 2.0,
                                 crop_vb.width() * scale, crop_vb.height() * scale);
        const QRectF full_target(crop_target.left() - (crop_vb.left() - vb.left()) * scale,
                                 crop_target.top() - (crop_vb.top() - vb.top()) * scale,
                                 vb.width() * scale, vb.height() * scale);

        QPainterPath clip;
        clip.addRoundedRect(stage, 12, 12);
        p.save();
        p.setClipPath(clip);
        svg_->render(&p, full_target);
        paint_shell_finish_tint(p, *svg_, shell_finish_, full_target, vb);

        QStringList l_el, r_el, a_el;
        discover_led_elements(*svg_, l_el, r_el, a_el);
        paint_diffused_chamber_glow(p, *svg_, l_el, r_el, a_el, full_target, vb, c_left, c_right,
                                    intensity * 0.92);

        // Restored miniature SVG components (keep non-LED buttons like dpi-cap unlit in shell finish)
        const QColor g2 = blend_colors(c_left, c_right, 0.5);
        for (const auto& elem : extra_elements_) {
            const QString qelem = QString::fromStdString(elem);
            if (qelem.contains("led", Qt::CaseInsensitive)) {
                paint_svg_element_glow_highlight(p, *svg_, qelem, full_target, vb,
                                                 intensity > 0.05 ? g2 : pal.primary, 0.42);
            }
        }
        p.restore();
    } else {
        QColor g2 = blend_colors(c_left, c_right, 0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(g2.red(), g2.green(), g2.blue(), intensity > 0.01 ? 185 : 55));
        p.drawEllipse(stage.center(), 14, 14);
    }

    QFont f = font();
    f.setPointSize(9);
    f.setWeight(selected_ ? QFont::Bold : QFont::DemiBold);
    p.setFont(f);
    p.setPen(selected_ ? pal.on_primary_container : pal.text);
    p.drawText(QRectF(card.left() + 6, card.bottom() - 24, card.width() - 12, 18),
               Qt::AlignCenter,
               fontMetrics().elidedText(QString::fromStdString(effect_.name), Qt::ElideRight,
                                        static_cast<int>(card.width() - 12)));
}

}  // namespace perry::ui
