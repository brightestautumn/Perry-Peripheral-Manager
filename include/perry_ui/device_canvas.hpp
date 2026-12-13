#pragma once

#include <QColor>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>
#include <memory>
#include <vector>

#include "perry_sdk/facets.hpp"

class QSvgRenderer;
class QVariantAnimation;

namespace perry::ui {

/// Universal layered SVG interactive peripheral canvas ("The physical device is the interface").
/// Supports:
/// - True SVG silhouette tapped & hovered component highlights (shape-exact, zero bounding boxes)
/// - Diffused LED zone / honeycomb / wheel / logo illumination across Controls & LightingPreview
/// - Optional shell finish tinting ("white", "red", "black")
/// - Clean VACANT placeholder space when no module illustration or default category SVG is set
/// - Collision-free small-screen responsive callout positioning with elbow leader lines
class DeviceCanvasWidget : public QWidget {
    Q_OBJECT
public:
    enum class CanvasMode {
        Controls,         // Interactive button/component selection + callout badges
        LightingPreview,  // Live lighting glow visualization on device artwork
        ThumbnailOnly,    // Calm preview for Home cards
    };

    explicit DeviceCanvasWidget(QWidget* parent = nullptr);
    ~DeviceCanvasWidget() override;

    void set_mode(CanvasMode mode);
    void set_category(perry::sdk::DeviceCategory cat);
    void set_svg_file(const QString& svg_path);
    void set_shell_finish(const QString& finish_id);
    void set_animations_enabled(bool enabled);
    void set_controls(const std::vector<perry::sdk::ControlInputSpec>& inputs,
                      const std::vector<perry::sdk::ControlBindingState>& bindings);
    void set_selected_control(const QString& control_id);
    void set_reactive_mask(std::uint32_t mask, bool interactive);
    void set_lighting_preview(const QColor& primary,
                              const QVector<QColor>& palette,
                              const QString& effect_pattern,
                              double level_norm,
                              double phase_sec);
    void set_connected(bool connected);
    void trigger_flash();

    QRectF control_screen_rect(const QString& control_id) const;

signals:
    void control_clicked(const QString& control_id);
    void reactive_toggled(int index);
    void background_clicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct LayoutCallout {
        int index = -1;
        QString control_id;
        QString label;
        QString badge;
        QPointF device_anchor;  // Normalized or pixel device anchor
        QRectF pill_rect;
        QRectF hit_zone;
        bool on_left = true;
        bool programmable = true;
    };

    void recompute_svg_elements();
    std::vector<LayoutCallout> compute_collision_free_callouts(const QRectF& svg_rect) const;
    QRectF fitted_svg_rect() const;

    CanvasMode mode_ = CanvasMode::Controls;
    perry::sdk::DeviceCategory category_ = perry::sdk::DeviceCategory::Other;
    std::unique_ptr<QSvgRenderer> svg_;
    QString svg_path_;
    QString shell_finish_ = "white";
    bool animations_enabled_ = true;
    bool connected_ = false;

    std::vector<perry::sdk::ControlInputSpec> inputs_;
    std::vector<perry::sdk::ControlBindingState> bindings_;
    QMap<QString, QRectF> element_norm_rects_;  // svg_element_id -> normalized rect within viewBox
    QStringList led_left_elems_;
    QStringList led_right_elems_;
    QStringList led_accent_elems_;

    QString hovered_id_;
    QString selected_id_;
    QString prev_selected_id_;
    double selection_progress_ = 1.0;
    QVariantAnimation* sel_anim_ = nullptr;
    int reactive_mask_ = 0;
    bool reactive_interactive_ = false;

    QColor light_primary_{"#0077FF"};
    QVector<QColor> light_palette_;
    QString effect_pattern_ = "static";
    double light_level_norm_ = 1.0;
    double light_phase_ = 0.0;
    double flash_boost_ = 0.0;
};

/// Square miniature lighting effect preview card (with restored DPI button highlight when defined).
class EffectPreviewCard : public QWidget {
    Q_OBJECT
public:
    explicit EffectPreviewCard(const perry::sdk::LightingEffectSpec& effect, QWidget* parent = nullptr);
    ~EffectPreviewCard() override;

    void set_svg_path(const QString& svg_path, const std::vector<std::string>& extra_elements = {});
    void set_shell_finish(const QString& finish_id);
    void set_selected(bool selected);
    void set_preview_colors(const QColor& primary, const QVector<QColor>& palette);
    void advance_frame(double elapsed_sec);
    const std::string& effect_id() const { return effect_.id; }

    QSize sizeHint() const override { return QSize(108, 108); }
    QSize minimumSizeHint() const override { return QSize(96, 96); }

signals:
    void clicked(const std::string& effect_id);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    perry::sdk::LightingEffectSpec effect_;
    std::unique_ptr<QSvgRenderer> svg_;
    std::vector<std::string> extra_elements_;
    bool selected_ = false;
    QString shell_finish_ = "white";
    QColor primary_{"#0077FF"};
    QVector<QColor> palette_;
    double elapsed_ = 0.0;
};

}  // namespace perry::ui
