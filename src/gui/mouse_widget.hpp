#pragma once

#include <QColor>
#include <QPainterPath>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QWidget>

#include <array>
#include <chrono>
#include <vector>

#include "lighting_engine.hpp"
#include "phantom_air/constants.hpp"
#include "phantom_air/device_spec.hpp"
#include "phantom_air/models.hpp"
#include "theme.hpp"

class QTimer;
class QVariantAnimation;

namespace phantom_air::gui {

/// Interactive Vector Device Preview Canvas:
/// - Static chassis presentation on Controls/non-lighting pages (`live_rgb_preview == false`)
/// - Accurate hardware RGB effect preview on Lighting page (`live_rgb_preview == true`)
/// - Tap-to-remap selection on Controls (`selected_button == -1` by default; `background_clicked` unfocuses)
/// - Material Expressive radio/check toggles on callouts during Button Response lighting mode
/// - Multi-device ready via `set_device_spec` (`Mouse`, `Keyboard`, `Gamepad`)
class MouseInteractiveWidget : public QWidget {
    Q_OBJECT

public:
    explicit MouseInteractiveWidget(QWidget* parent = nullptr);

    void set_device_spec(const DeviceSpec& spec);
    void set_profile(const Profile& profile);
    void set_mouse_finish(MouseFinish finish);
    void set_connected(bool connected);
    void set_live_rgb_preview(bool enabled);
    void set_button_response_overlay(bool enabled);
    void set_selected_button(int index, bool animate = true);
    void trigger_reactive_flash();

    int selected_button() const { return selected_button_; }
    bool button_response_overlay() const { return button_response_overlay_; }
    QRect callout_global_rect(int button_index) const;

signals:
    void button_selected(int button_index);
    void button_reactive_toggled(int button_index);
    void background_clicked();
    void finish_selected(MouseFinish finish);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;

private:
    void build_hit_regions();
    QRectF compute_mouse_rect() const;
    std::array<QRectF, kButtonCount> compute_callout_rects(const QRectF& mouse_rect) const;
    QPointF widget_to_svg(const QPointF& widget_pos, const QRectF& mouse_rect) const;
    int hit_test(const QPointF& widget_pos) const;
    bool animation_needed() const;
    void sync_timer();

    void paint_button_highlight(QPainter& p, int button_index, qreal weight) const;
    void paint_all_callouts(QPainter& p, const QRectF& mouse_rect) const;
    void paint_material_radio_indicator(QPainter& p, const QPointF& center, bool checked,
                                        bool hovered) const;

    DeviceSpec spec_;
    Profile profile_;
    MouseFinish finish_ = MouseFinish::White;
    bool connected_ = false;
    bool live_rgb_preview_ = false;
    bool button_response_overlay_ = false;

    int selected_button_ = -1;
    int prev_selected_button_ = -1;
    qreal selection_progress_ = 0.0;
    int hovered_button_ = -1;

    std::array<QPainterPath, kButtonCount> visual_paths_;
    std::array<QPainterPath, kButtonCount> hit_paths_;
    std::array<QPointF, kButtonCount> anchor_pts_;

    QTimer* anim_timer_ = nullptr;
    QVariantAnimation* switch_anim_ = nullptr;
    std::chrono::steady_clock::time_point anim_start_;
    bool has_reactive_flash_ = false;
    std::chrono::steady_clock::time_point last_reactive_flash_{};
};

}  // namespace phantom_air::gui
