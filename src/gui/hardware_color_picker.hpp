#pragma once

#include <QColor>
#include <QFrame>
#include <QVector>
#include <QWidget>

#include "phantom_air/device_spec.hpp"

class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

namespace phantom_air::gui {

class SwatchTileButton;
class ColorWheelWidget;

/// Discrete + free-wheel Material Expressive hardware color picker showing exact 4-bit (0..15)
/// or 8-bit (0..255) color values alongside the live HID report bytes sent to the mouse.
class HardwareColorPicker : public QWidget {
    Q_OBJECT

public:
    explicit HardwareColorPicker(ColorDepth depth = ColorDepth::Nib4Bit,
                                 QWidget* parent = nullptr);

    void set_depth(ColorDepth depth);
    void set_free_rgb_enabled(bool enabled);
    void set_swatches(const QVector<QColor>& swatches);
    void set_color(const QColor& color);
    void set_hardware_slot(int slot);
    void set_recorded_summary(const QString& text);
    QColor color() const;
    void set_picker_enabled(bool enabled, const QString& note = QString());

signals:
    void color_changing(const QColor& color);
    void color_committed(const QColor& color);

private:
    QColor quantize(const QColor& col) const;
    void rebuild_swatch_grid();
    void sync_subwidgets();
    void emit_channel_change(bool committed);

    ColorDepth depth_ = ColorDepth::Nib4Bit;
    bool free_rgb_enabled_ = true;
    int hw_slot_ = 0;
    QColor current_color_{0xFF, 0x00, 0x00};
    bool updating_ = false;

    QVector<QColor> swatches_;
    QVector<SwatchTileButton*> swatch_buttons_;
    QWidget* grid_host_ = nullptr;
    QWidget* wheel_host_ = nullptr;
    ColorWheelWidget* wheel_ = nullptr;
    QSlider* val_slider_ = nullptr;
    QLabel* val_num_lbl_ = nullptr;
    QWidget* sliders_host_ = nullptr;
    QWidget* preview_pill_ = nullptr;
    QLineEdit* hex_edit_ = nullptr;
    QLabel* depth_caption_ = nullptr;
    QLabel* hw_readout_lbl_ = nullptr;
    QLabel* recorded_lbl_ = nullptr;
    QSlider* r_slider_ = nullptr;
    QSlider* g_slider_ = nullptr;
    QSlider* b_slider_ = nullptr;
    QLabel* r_val_lbl_ = nullptr;
    QLabel* g_val_lbl_ = nullptr;
    QLabel* b_val_lbl_ = nullptr;
    QLabel* overlay_note_ = nullptr;
};

/// Floating Material Expressive popup wrapping HardwareColorPicker for inline stage/slot editing.
class HardwareColorPopup : public QFrame {
    Q_OBJECT

public:
    explicit HardwareColorPopup(ColorDepth depth = ColorDepth::Nib4Bit,
                                QWidget* parent = nullptr);

    void open_for(QWidget* anchor, const QString& title, const QColor& initial);
    HardwareColorPicker* picker() const { return picker_; }

signals:
    void color_committed(const QColor& color);
    void closed();

protected:
    void hideEvent(QHideEvent* event) override;

private:
    QLabel* title_lbl_ = nullptr;
    HardwareColorPicker* picker_ = nullptr;
};

}  // namespace phantom_air::gui
