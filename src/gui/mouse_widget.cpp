#include "mouse_widget.hpp"

#include <QEasingCurve>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

namespace phantom_air::gui {

namespace {

constexpr std::array<const char*, kButtonCount> kShortLabels = {
    "Left Click",
    "Right Click",
    "Scroll Wheel",
    "Back",
    "Forward",
    "DPI Switch",
};

}  // namespace

MouseInteractiveWidget::MouseInteractiveWidget(QWidget* parent)
    : QWidget(parent),
      anim_start_(std::chrono::steady_clock::now() - std::chrono::milliseconds(1450)) {
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    build_hit_regions();

    anim_timer_ = new QTimer(this);
    connect(anim_timer_, &QTimer::timeout, this, [this]() {
        update();
        if (!animation_needed()) {
            anim_timer_->stop();
        }
    });

    switch_anim_ = new QVariantAnimation(this);
    switch_anim_->setDuration(190);
    switch_anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(switch_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        selection_progress_ = val.toReal();
        update();
    });

    sync_timer();
}

QSize MouseInteractiveWidget::minimumSizeHint() const {
    return QSize(320, 310);
}

QSize MouseInteractiveWidget::sizeHint() const {
    return QSize(520, 560);
}

void MouseInteractiveWidget::build_hit_regions() {
    const auto& svg = shared_mouse_svg();
    QPainterPath center_cutouts;
    if (svg.center_seam_well) center_cutouts = center_cutouts.united(svg.center_seam_well->path);
    if (svg.dpi_housing) center_cutouts = center_cutouts.united(svg.dpi_housing->path);

    if (svg.plate_left) {
        visual_paths_[0] = svg.plate_left->path.subtracted(center_cutouts);
        hit_paths_[0] = visual_paths_[0];
        anchor_pts_[0] = QPointF(160.0, 215.0);
    }
    if (svg.plate_right) {
        visual_paths_[1] = svg.plate_right->path.subtracted(center_cutouts);
        hit_paths_[1] = visual_paths_[1];
        anchor_pts_[1] = QPointF(488.0, 215.0);
    }

    QRectF wheel_box(276.0, 144.0, 96.0, 202.0);
    {
        QPainterPath wp;
        wp.addRoundedRect(wheel_box, 26.0, 26.0);
        visual_paths_[2] = wp;
        QPainterPath exp;
        exp.addRoundedRect(wheel_box.adjusted(-12, -10, 12, 10), 28.0, 28.0);
        hit_paths_[2] = exp;
        anchor_pts_[2] = QPointF(352.0, 245.0);
    }

    if (svg.back_base) {
        visual_paths_[3] = svg.back_base->path;
        if (svg.back_cap) visual_paths_[3] = visual_paths_[3].united(svg.back_cap->path);
        QPainterPath exp;
        exp.addRoundedRect(visual_paths_[3].boundingRect().adjusted(-24, -14, 24, 14), 14.0, 14.0);
        hit_paths_[3] = exp;
        anchor_pts_[3] = QPointF(22.0, 692.0);
    }
    if (svg.forward_base) {
        visual_paths_[4] = svg.forward_base->path;
        if (svg.forward_cap) visual_paths_[4] = visual_paths_[4].united(svg.forward_cap->path);
        QPainterPath exp;
        exp.addRoundedRect(visual_paths_[4].boundingRect().adjusted(-24, -14, 24, 14), 14.0, 14.0);
        hit_paths_[4] = exp;
        anchor_pts_[4] = QPointF(14.0, 488.0);
    }
    if (svg.dpi_housing) {
        visual_paths_[5] = svg.dpi_housing->path;
        QPainterPath exp;
        exp.addRoundedRect(svg.dpi_housing->path.boundingRect().adjusted(-14, -10, 14, 10), 18.0, 18.0);
        hit_paths_[5] = exp;
        anchor_pts_[5] = QPointF(346.0, 466.0);
    }
}

bool MouseInteractiveWidget::animation_needed() const {
    if (has_reactive_flash_) return true;
    if (!live_rgb_preview_) return false;
    if (profile_.lighting.brightness <= 0) return false;
    const auto m = profile_.lighting.mode;
    if (m == LightingMode::Reactive) {
        return has_reactive_flash_;
    }
    return m != LightingMode::Off && m != LightingMode::DpiStatic &&
           m != LightingMode::SingleStatic;
}

void MouseInteractiveWidget::sync_timer() {
    if (animation_needed()) {
        if (!anim_timer_->isActive()) anim_timer_->start(45);
    } else {
        anim_timer_->stop();
    }
}

void MouseInteractiveWidget::set_device_spec(const DeviceSpec& spec) {
    spec_ = spec;
    update();
}

void MouseInteractiveWidget::set_live_rgb_preview(bool enabled) {
    if (live_rgb_preview_ == enabled) return;
    live_rgb_preview_ = enabled;
    sync_timer();
    update();
}

void MouseInteractiveWidget::set_button_response_overlay(bool enabled) {
    if (button_response_overlay_ == enabled) return;
    button_response_overlay_ = enabled;
    if (hovered_button_ >= 0) {
        setToolTip(QString());
    }
    update();
}

QRect MouseInteractiveWidget::callout_global_rect(int button_index) const {
    if (button_index < 0 || button_index >= static_cast<int>(kButtonCount)) {
        return QRect(mapToGlobal(rect().center()), QSize(1, 1));
    }
    const QRectF mrect = compute_mouse_rect();
    const auto rects = compute_callout_rects(mrect);
    const QRectF& local = rects[static_cast<std::size_t>(button_index)];
    QPoint tl = mapToGlobal(local.topLeft().toPoint());
    return QRect(tl, local.size().toSize());
}

void MouseInteractiveWidget::set_profile(const Profile& profile) {
    profile_ = profile;
    sync_timer();
    update();
}

void MouseInteractiveWidget::set_mouse_finish(MouseFinish finish) {
    finish_ = finish;
    update();
}

void MouseInteractiveWidget::set_connected(bool connected) {
    connected_ = connected;
    update();
}

void MouseInteractiveWidget::trigger_reactive_flash() {
    has_reactive_flash_ = true;
    last_reactive_flash_ = std::chrono::steady_clock::now();
    sync_timer();
    update();
}

void MouseInteractiveWidget::set_selected_button(int index, bool animate) {
    if (index < 0 || index >= static_cast<int>(kButtonCount)) {
        if (selected_button_ < 0 && selection_progress_ <= 0.01) return;
        prev_selected_button_ = selected_button_;
        selected_button_ = -1;
        if (!animate) {
            switch_anim_->stop();
            prev_selected_button_ = -1;
            selection_progress_ = 0.0;
            update();
            return;
        }
        selection_progress_ = 0.0;
        switch_anim_->stop();
        switch_anim_->setStartValue(0.0);
        switch_anim_->setEndValue(1.0);
        switch_anim_->start();
        return;
    }
    if (!animate) {
        switch_anim_->stop();
        prev_selected_button_ = index;
        selected_button_ = index;
        selection_progress_ = 1.0;
        update();
        return;
    }
    if (index == selected_button_) {
        update();
        return;
    }
    prev_selected_button_ = selected_button_;
    selected_button_ = index;
    selection_progress_ = 0.0;
    switch_anim_->stop();
    switch_anim_->setStartValue(0.0);
    switch_anim_->setEndValue(1.0);
    switch_anim_->start();
}

QRectF MouseInteractiveWidget::compute_mouse_rect() const {
    const auto& vb = shared_mouse_svg().view_box;
    const double wing_w = std::clamp(width() * 0.29, 108.0, 166.0);
    const double avail_w = std::max(72.0, width() - 2.0 * wing_w - 24.0);
    const double avail_h = std::max(140.0, height() - 32.0);

    const double aspect = vb.width() / vb.height();
    double tw = avail_w;
    double th = tw / aspect;
    if (th > avail_h) {
        th = avail_h;
        tw = th * aspect;
    }
    double x0 = (width() - tw) * 0.5;
    double y0 = (height() - th) * 0.5;
    return QRectF(x0, y0, tw, th);
}

std::array<QRectF, kButtonCount> MouseInteractiveWidget::compute_callout_rects(
    const QRectF& mrect) const {
    std::array<QRectF, kButtonCount> rects{};
    const double left_space = std::max(102.0, mrect.left() - 18.0);
    const double right_space = std::max(102.0, width() - mrect.right() - 18.0);
    const double card_w_l = std::clamp(left_space, 102.0, 158.0);
    const double card_w_r = std::clamp(right_space, 102.0, 158.0);
    const double card_h = (width() < 430) ? 44.0 : 48.0;

    const double xl = std::max(10.0, mrect.left() - card_w_l - 10.0);
    const double xr = std::min(static_cast<double>(width()) - card_w_r - 10.0, mrect.right() + 10.0);

    auto y_svg = [&](double svg_y) -> double {
        const auto& vb = shared_mouse_svg().view_box;
        return mrect.top() + (svg_y / vb.height()) * mrect.height();
    };

    rects[0] = QRectF(xl, std::max(12.0, y_svg(175.0) - card_h * 0.5), card_w_l, card_h);
    rects[4] = QRectF(xl, y_svg(485.0) - card_h * 0.5, card_w_l, card_h);
    rects[3] = QRectF(xl, std::min(static_cast<double>(height()) - card_h - 12.0,
                                   y_svg(692.0) - card_h * 0.5),
                      card_w_l, card_h);

    rects[1] = QRectF(xr, std::max(12.0, y_svg(175.0) - card_h * 0.5), card_w_r, card_h);
    rects[2] = QRectF(xr, y_svg(335.0) - card_h * 0.5, card_w_r, card_h);
    rects[5] = QRectF(xr, std::min(static_cast<double>(height()) - card_h - 12.0,
                                   y_svg(505.0) - card_h * 0.5),
                      card_w_r, card_h);

    return rects;
}

QPointF MouseInteractiveWidget::widget_to_svg(const QPointF& widget_pos,
                                              const QRectF& mrect) const {
    const auto& vb = shared_mouse_svg().view_box;
    double sx = (widget_pos.x() - mrect.x()) * (vb.width() / mrect.width()) + vb.x();
    double sy = (widget_pos.y() - mrect.y()) * (vb.height() / mrect.height()) + vb.y();
    return QPointF(sx, sy);
}

int MouseInteractiveWidget::hit_test(const QPointF& widget_pos) const {
    QRectF mrect = compute_mouse_rect();
    auto rects = compute_callout_rects(mrect);
    for (std::size_t i = 0; i < kButtonCount; ++i) {
        if (rects[i].contains(widget_pos)) return static_cast<int>(i);
    }

    QPointF svg_pt = widget_to_svg(widget_pos, mrect);
    constexpr std::array<int, kButtonCount> order = {2, 5, 4, 3, 0, 1};
    for (int btn : order) {
        if (hit_paths_[static_cast<std::size_t>(btn)].contains(svg_pt)) return btn;
    }
    return -1;
}

void MouseInteractiveWidget::mouseMoveEvent(QMouseEvent* event) {
    int hit = hit_test(event->position());
    if (hit != hovered_button_) {
        hovered_button_ = hit;
        setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (hit >= 0) {
            if (button_response_overlay_) {
                bool on = (profile_.lighting.react_button_mask & (1U << hit)) != 0;
                setToolTip(QString("%1 — %2 button response flash")
                               .arg(kShortLabels[static_cast<std::size_t>(hit)])
                               .arg(on ? "Included in" : "Excluded from"));
            } else {
                const auto& binding = profile_.buttons[static_cast<std::size_t>(hit)];
                setToolTip(QString("%1 — %2")
                               .arg(kShortLabels[static_cast<std::size_t>(hit)])
                               .arg(QString::fromStdString(binding.label)));
            }
        } else {
            setToolTip(QString());
        }
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void MouseInteractiveWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (profile_.lighting.mode == LightingMode::Reactive) {
            trigger_reactive_flash();
        }
        int hit = hit_test(event->position());
        if (button_response_overlay_) {
            if (hit >= 0) {
                emit button_reactive_toggled(hit);
            }
        } else if (hit >= 0) {
            set_selected_button(hit, true);
            emit button_selected(hit);
        } else {
            set_selected_button(-1, true);
            emit background_clicked();
        }
    }
    QWidget::mousePressEvent(event);
}

void MouseInteractiveWidget::leaveEvent(QEvent* event) {
    if (hovered_button_ != -1) {
        hovered_button_ = -1;
        setCursor(Qt::ArrowCursor);
        update();
    }
    QWidget::leaveEvent(event);
}

void MouseInteractiveWidget::paint_button_highlight(QPainter& p, int button_index,
                                                    qreal weight) const {
    if (button_index < 0 || button_index >= static_cast<int>(kButtonCount) || weight <= 0.01) {
        return;
    }
    const QPainterPath& vp = visual_paths_[static_cast<std::size_t>(button_index)];
    if (vp.isEmpty()) return;

    const auto& vis = finish_visuals_for(finish_);
    p.save();
    QColor fill = vis.svg_highlight;
    fill.setAlpha(static_cast<int>(46 * weight));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawPath(vp);

    QColor stroke = vis.svg_highlight;
    stroke.setAlpha(static_cast<int>(240 * weight));
    p.setPen(QPen(stroke, 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(vp);
    p.restore();
}

void MouseInteractiveWidget::paint_material_radio_indicator(QPainter& p,
                                                            const QPointF& center,
                                                            bool checked,
                                                            bool hovered) const {
    const auto& pal = current_dynamic_palette();
    const double r = 9.0;
    p.save();
    if (checked) {
        p.setPen(QPen(pal.primary, 2.0));
        p.setBrush(pal.primary);
        p.drawEllipse(center, r, r);

        // Sharp Material Expressive inner checkmark
        QPainterPath chk;
        chk.moveTo(center.x() - 4.0, center.y() + 0.2);
        chk.lineTo(center.x() - 1.2, center.y() + 3.1);
        chk.lineTo(center.x() + 4.4, center.y() - 2.8);
        p.setPen(QPen(pal.on_primary, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(chk);
    } else {
        QColor ring = hovered ? pal.primary : pal.text_muted;
        p.setPen(QPen(ring, 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(center, r, r);
    }
    p.restore();
}

void MouseInteractiveWidget::paint_all_callouts(QPainter& p, const QRectF& mrect) const {
    const auto& pal = current_dynamic_palette();
    const auto& vis = finish_visuals_for(finish_);
    const auto& vb = shared_mouse_svg().view_box;
    const double sx = mrect.width() / vb.width();
    const double sy = mrect.height() / vb.height();
    auto rects = compute_callout_rects(mrect);

    auto blend = [](const QColor& a, const QColor& b, qreal t) {
        return QColor(
            static_cast<int>(std::llround(a.red() + (b.red() - a.red()) * t)),
            static_cast<int>(std::llround(a.green() + (b.green() - a.green()) * t)),
            static_cast<int>(std::llround(a.blue() + (b.blue() - a.blue()) * t)));
    };

    p.save();
    for (std::size_t i = 0; i < kButtonCount; ++i) {
        const int bi = static_cast<int>(i);
        qreal sel_w = 0.0;
        if (!button_response_overlay_) {
            if (bi == selected_button_) sel_w = selection_progress_;
            else if (bi == prev_selected_button_ && prev_selected_button_ >= 0) {
                sel_w = 1.0 - selection_progress_;
            }
        }
        const bool is_hov = (bi == hovered_button_);
        const bool react_on = (profile_.lighting.react_button_mask & (1U << i)) != 0;
        const QColor tone = vis.label_palette[i];
        const QRectF& card = rects[i];
        const bool is_left_wing = (i == 0 || i == 3 || i == 4);

        QPointF anchor(mrect.x() + anchor_pts_[i].x() * sx,
                       mrect.y() + anchor_pts_[i].y() * sy);
        QPointF port = is_left_wing
                           ? QPointF(card.right(), card.center().y())
                           : QPointF(card.left(), card.center().y());

        double dy = std::abs(port.y() - anchor.y());
        double dir_x = is_left_wing ? -1.0 : 1.0;
        double elbow_dx = std::clamp(dy * 0.70, 8.0, std::abs(port.x() - anchor.x()) * 0.5);
        QPointF elbow(anchor.x() + dir_x * elbow_dx, port.y());

        QPainterPath leader;
        leader.moveTo(anchor);
        if (dy > 4.0) leader.lineTo(elbow);
        leader.lineTo(port);

        const qreal line_weight = button_response_overlay_ ? (react_on ? 0.85 : 0.15) : sel_w;
        QColor line_col = blend(tone, vis.svg_highlight, line_weight);
        line_col.setAlpha(static_cast<int>(135 + 110 * std::max(line_weight, is_hov ? 0.5 : 0.0)));
        p.setPen(QPen(line_col, 1.2 + 0.8 * line_weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(leader);

        p.setPen(Qt::NoPen);
        p.setBrush(line_col);
        p.drawEllipse(anchor, 2.3 + 1.2 * line_weight, 2.3 + 1.2 * line_weight);

        QColor base_bg = is_hov ? pal.dropdown_bg : pal.surface;
        QColor card_bg = button_response_overlay_
                             ? (react_on ? blend(base_bg, pal.primary_container, 0.75) : base_bg)
                             : blend(base_bg, pal.primary_container, sel_w);
        p.setBrush(card_bg);
        p.setPen(button_response_overlay_
                     ? QPen(react_on ? pal.primary : QColor(255, 255, 255, 28), 1.3)
                     : Qt::NoPen);
        p.drawRoundedRect(card, 14.0, 14.0);

        QRectF txt_box = card.adjusted(10.0, 6.0, -10.0, -6.0);
        if (button_response_overlay_) {
            QPointF radio_c = is_left_wing
                                  ? QPointF(card.left() + 15.0, card.center().y())
                                  : QPointF(card.right() - 15.0, card.center().y());
            paint_material_radio_indicator(p, radio_c, react_on, is_hov);
            if (is_left_wing) {
                txt_box.setLeft(txt_box.left() + 20.0);
            } else {
                txt_box.setRight(txt_box.right() - 20.0);
            }
        }
        const Qt::Alignment align = is_left_wing ? Qt::AlignLeft : Qt::AlignRight;

        QFont f_head(font().family());
        f_head.setPixelSize(13);
        f_head.setWeight((sel_w > 0.4 || (button_response_overlay_ && react_on))
                             ? QFont::Bold
                             : QFont::DemiBold);
        p.setFont(f_head);
        p.setPen(blend(tone, pal.on_primary_container,
                       (button_response_overlay_ ? (react_on ? 0.65 : 0.0) : sel_w * 0.7)));
        QFontMetrics fm_h(f_head);
        QString head_txt = fm_h.elidedText(kShortLabels[i], Qt::ElideRight,
                                           static_cast<int>(txt_box.width()));
        p.drawText(txt_box.adjusted(0, 0, 0, -16), align | Qt::AlignVCenter, head_txt);

        QFont f_sub(font().family());
        f_sub.setPixelSize(12);
        f_sub.setWeight(QFont::Normal);
        p.setFont(f_sub);
        p.setPen(blend(pal.text_muted, pal.text,
                       button_response_overlay_ ? (react_on ? 0.85 : 0.0) : sel_w * 0.85));
        QFontMetrics fm_s(f_sub);
        const QString sub_raw = button_response_overlay_
                                    ? QString(react_on ? "Active" : "Muted")
                                    : QString::fromStdString(profile_.buttons[i].label);
        QString act_lbl = fm_s.elidedText(sub_raw, Qt::ElideRight,
                                          static_cast<int>(txt_box.width()));
        p.drawText(txt_box.adjusted(0, 17, 0, 0), align | Qt::AlignVCenter, act_lbl);
    }
    p.restore();
}

void MouseInteractiveWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& pal = current_dynamic_palette();
    QPainterPath clip;
    clip.addRoundedRect(QRectF(rect()), 24.0, 24.0);
    p.setClipPath(clip);
    p.fillRect(rect(), pal.surface_low);

    const auto& svg = shared_mouse_svg();
    if (!svg.chassis) return;

    const auto now = std::chrono::steady_clock::now();
    const double elapsed = live_rgb_preview_
                               ? std::chrono::duration<double>(now - anim_start_).count()
                               : 0.0;
    double flash_age = -1.0;
    if (has_reactive_flash_) {
        flash_age = std::chrono::duration<double>(now - last_reactive_flash_).count();
        if (flash_age > 0.5) has_reactive_flash_ = false;
    }

    // Keep chassis calm/static when not on the Lighting page (`live_rgb_preview_ == false`).
    LightingSettings render_lighting = profile_.lighting;
    if (!live_rgb_preview_) {
        if (render_lighting.mode != LightingMode::Off) {
            render_lighting.mode = LightingMode::DpiStatic;
            render_lighting.brightness = 5;
        }
    }
    const BulbPair bulbs = evaluate_two_bulbs(elapsed, render_lighting,
                                              profile_.dpi_stages,
                                              profile_.active_dpi_stage, flash_age);

    const QRectF mrect = compute_mouse_rect();
    const double sx = mrect.width() / svg.view_box.width();
    const double sy = mrect.height() / svg.view_box.height();
    const QColor active_stage_col(QString::fromStdString(
        profile_.dpi_stages[static_cast<std::size_t>(profile_.active_dpi_stage)].color));

    p.save();
    p.translate(mrect.x(), mrect.y());
    p.scale(sx, sy);

    p.save();
    p.translate(0.0, 10.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 75));
    p.drawPath(svg.chassis->path);
    p.restore();

    paint_two_bulb_top_chambers(p, svg, bulbs, render_lighting.brightness,
                                active_stage_col, finish_, connected_, true);

    if (button_response_overlay_) {
        for (std::size_t i = 0; i < kButtonCount; ++i) {
            bool on = (profile_.lighting.react_button_mask & (1U << i)) != 0;
            if (on) {
                paint_button_highlight(p, static_cast<int>(i), 0.65);
            }
        }
        if (hovered_button_ >= 0) {
            paint_button_highlight(p, hovered_button_, 0.90);
        }
    } else {
        if (hovered_button_ >= 0 && hovered_button_ != selected_button_) {
            paint_button_highlight(p, hovered_button_, 0.42);
        }
        if (prev_selected_button_ >= 0 && prev_selected_button_ != selected_button_ &&
            selection_progress_ < 0.99) {
            paint_button_highlight(p, prev_selected_button_, 1.0 - selection_progress_);
        }
        if (selected_button_ >= 0) {
            paint_button_highlight(p, selected_button_, selection_progress_);
        }
    }
    p.restore();

    paint_all_callouts(p, mrect);
}

}  // namespace phantom_air::gui
