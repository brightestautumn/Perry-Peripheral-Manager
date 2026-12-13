#pragma once

#include <QColor>
#include <QVector>
#include <QWidget>

#include "perry_sdk/types.hpp"

class QLabel;
class QPushButton;
class QSlider;
class QToolButton;
class QHBoxLayout;

namespace perry::ui {

class MaterialDropdown;

/// Circular HSV wheel supporting continuous (1M+ / 16.7M), 4-bit (4,096), or indexed colors.
class ColorWheelWidget : public QWidget {
    Q_OBJECT
public:
    explicit ColorWheelWidget(QWidget* parent = nullptr);

    void set_color_range(const perry::sdk::LightingColorRange& range);
    void set_color(const QColor& c);
    QColor color() const { return color_; }

    QSize sizeHint() const override { return QSize(236, 236); }
    QSize minimumSizeHint() const override { return QSize(200, 200); }

signals:
    void color_picked(const QColor& color);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void update_from_pos(const QPointF& pos);
    void rebuild_wheel_cache();

    perry::sdk::LightingColorRange range_;
    QColor color_{"#0077FF"};
    int value_255_ = 255;
    QImage wheel_cache_;
    int cached_diam_ = 0;
    bool dragging_ = false;
};

/// Material 3 Expressive custom lighting palette / entry strip supporting any slot count.
/// Uses M3 chips (toggle-active dot + swatch color + crisp focus ring) rather than green checkboxes.
class CustomPaletteWidget : public QWidget {
    Q_OBJECT
public:
    explicit CustomPaletteWidget(QWidget* parent = nullptr);

    void set_palette_config(const std::vector<std::string>& colors,
                            std::uint32_t enabled_mask,
                            int active_slot,
                            bool variable_size,
                            int min_slots,
                            int max_slots);

signals:
    void slot_selected(int index);
    void slot_toggled(int index, bool enabled);
    void add_slot_requested();
    void remove_slot_requested();

private:
    void rebuild_chips();

    std::vector<std::string> colors_;
    std::uint32_t mask_ = 0x7F;
    int active_slot_ = 0;
    bool variable_size_ = false;
    int min_slots_ = 1;
    int max_slots_ = 32;
    QHBoxLayout* row_layout_ = nullptr;
};

/// Capability-adaptive lighting color control centerpiece:
/// Enlarged Color Wheel + side-by-side vertical Level & vertical Speed sliders + custom entries
/// (when provided/variable by hardware) — with NO redundant horizontal brightness slider.
class PerryColorWheelPanel : public QWidget {
    Q_OBJECT
public:
    explicit PerryColorWheelPanel(QWidget* parent = nullptr);

    void set_descriptor(const perry::sdk::LightingColorRange& range,
                        int min_level,
                        int max_level,
                        int min_speed,
                        int max_speed,
                        bool show_speed);

    void set_state(const QColor& color, int level, int speed,
                   const QString& readout_text = QString());

    void set_indexed_or_quick_stops(const QVector<QColor>& stops);

    /// Populate top-right Color Preset dropdown inside the Color Wheel card header.
    void set_presets(const std::vector<perry::sdk::ColorPreset>& presets,
                     const std::string& active_preset_id = "");
    void set_show_presets(bool show);

signals:
    void color_changed(const QColor& color);
    void level_changed(int level);
    void speed_changed(int speed);
    void preset_selected(const std::string& preset_id);
    void save_preset_requested();
    void delete_preset_requested(const std::string& preset_id);

private:
    void update_readout();

    perry::sdk::LightingColorRange range_;
    QColor current_{"#0077FF"};
    bool updating_ = false;
    bool preset_updating_ = false;
    std::vector<perry::sdk::ColorPreset> presets_;

    QWidget* header_swatch_ = nullptr;
    QLabel* hex_pill_ = nullptr;
    QLabel* range_caption_ = nullptr;
    QWidget* preset_host_ = nullptr;
    MaterialDropdown* preset_dd_ = nullptr;
    QPushButton* save_preset_btn_ = nullptr;
    QPushButton* del_preset_btn_ = nullptr;
    QLabel* readout_label_ = nullptr;

    ColorWheelWidget* wheel_ = nullptr;
    QWidget* quick_stops_host_ = nullptr;
    QWidget* level_col_ = nullptr;
    QWidget* speed_col_ = nullptr;
    QSlider* level_slider_ = nullptr;
    QLabel* level_val_ = nullptr;
    QSlider* speed_slider_ = nullptr;
    QLabel* speed_val_ = nullptr;
};

}  // namespace perry::ui
