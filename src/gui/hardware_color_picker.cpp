#include "hardware_color_picker.hpp"

#include <QAbstractButton>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

#include "flow_layout.hpp"
#include "material_widgets.hpp"
#include "phantom_air/constants.hpp"
#include "phantom_air/protocol.hpp"
#include "theme.hpp"

namespace phantom_air::gui {

class SwatchTileButton : public QAbstractButton {
public:
    explicit SwatchTileButton(const QColor& col, int tile_size = 30, QWidget* parent = nullptr)
        : QAbstractButton(parent), swatch_(col), tile_size_(tile_size) {
        setFixedSize(tile_size_, tile_size_);
        setCursor(Qt::PointingHandCursor);
        setToolTip(col.name(QColor::HexRgb).toUpper());
    }

    QColor swatch() const { return swatch_; }
    void set_selected(bool sel) {
        if (selected_ == sel) return;
        selected_ = sel;
        update();
    }

    QSize sizeHint() const override { return QSize(tile_size_, tile_size_); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto& pal = current_dynamic_palette();
        QRectF r = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
        if (selected_) {
            p.setPen(QPen(pal.text, 2.2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0), 10.0, 10.0);
        } else if (underMouse() && isEnabled()) {
            p.setPen(QPen(QColor(255, 255, 255, 110), 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(rect()).adjusted(1.2, 1.2, -1.2, -1.2), 10.0, 10.0);
        }

        QColor fill = swatch_;
        if (!isEnabled()) fill.setAlpha(95);
        p.setPen(QPen(QColor(0, 0, 0, 90), 1.0));
        p.setBrush(fill);
        p.drawRoundedRect(r, 8.0, 8.0);

        if (selected_) {
            double lum = 0.2126 * swatch_.redF() + 0.7152 * swatch_.greenF() +
                         0.0722 * swatch_.blueF();
            p.setPen(Qt::NoPen);
            p.setBrush(lum > 0.62 ? QColor("#111318") : QColor("#FFFFFF"));
            p.drawEllipse(r.center(), 4.2, 4.2);
        }
    }

private:
    QColor swatch_;
    int tile_size_ = 30;
    bool selected_ = false;
};

namespace {

constexpr qreal kWheelPi = 3.14159265358979323846;

}  // namespace

class ColorWheelWidget : public QWidget {
public:
    explicit ColorWheelWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedSize(144, 144);
        setCursor(Qt::PointingHandCursor);
        rebuild_disc();
    }

    void set_color(const QColor& col) {
        if (!col.isValid()) return;
        double h = col.hsvHueF();
        double s = col.hsvSaturationF();
        double v = col.valueF();
        if (h >= 0.0) hue_ = h;
        if (v > 0.0) sat_ = std::clamp(s, 0.0, 1.0);
        val_ = std::clamp(v, 0.0, 1.0);
        update();
    }

    double hue() const { return hue_; }
    double sat() const { return sat_; }

    std::function<void(const QColor&, bool)> on_pick;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.5;
        const qreal rad = (std::min(width(), height()) - 12) * 0.5;

        QPainterPath disc_clip;
        disc_clip.addEllipse(QPointF(cx, cy), rad, rad);

        p.save();
        p.setClipPath(disc_clip);
        p.drawImage(rect(), disc_image_);
        if (val_ < 0.999) {
            int dark_alpha = static_cast<int>(std::llround((1.0 - val_) * 255.0));
            p.fillRect(rect(), QColor(0, 0, 0, std::clamp(dark_alpha, 0, 255)));
        }
        p.restore();

        p.setPen(QPen(QColor(255, 255, 255, 55), 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(cx, cy), rad, rad);

        const qreal angle = hue_ * 2.0 * kWheelPi;
        const qreal px = cx + std::cos(angle) * sat_ * rad;
        const qreal py = cy - std::sin(angle) * sat_ * rad;

        QColor indicator = QColor::fromHsvF(hue_, sat_, val_);
        p.setPen(QPen(QColor("#111318"), 3.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(px, py), 6.2, 6.2);
        p.setPen(QPen(QColor("#FFFFFF"), 1.8));
        p.setBrush(indicator);
        p.drawEllipse(QPointF(px, py), 6.2, 6.2);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton || !isEnabled()) {
            QWidget::mousePressEvent(event);
            return;
        }
        dragging_ = true;
        if (val_ < 0.05) val_ = 1.0;
        pick_at(event->position(), false);
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!dragging_ || !isEnabled()) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        pick_at(event->position(), false);
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && dragging_) {
            dragging_ = false;
            pick_at(event->position(), true);
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    void rebuild_disc() {
        disc_image_ = QImage(size(), QImage::Format_ARGB32_Premultiplied);
        disc_image_.fill(Qt::transparent);
        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.5;
        const qreal rad = (std::min(width(), height()) - 12) * 0.5;
        for (int y = 0; y < height(); ++y) {
            for (int x = 0; x < width(); ++x) {
                qreal dx = x + 0.5 - cx;
                qreal dy = cy - (y + 0.5);
                qreal dist = std::hypot(dx, dy);
                if (dist > rad + 1.0) continue;
                qreal sat = std::clamp(dist / rad, 0.0, 1.0);
                qreal angle = std::atan2(dy, dx);
                if (angle < 0.0) angle += 2.0 * kWheelPi;
                qreal hue = angle / (2.0 * kWheelPi);
                QColor col = QColor::fromHsvF(hue, sat, 1.0);
                if (dist > rad) {
                    col.setAlphaF(std::clamp(rad + 1.0 - dist, 0.0, 1.0));
                }
                disc_image_.setPixelColor(x, y, col);
            }
        }
    }

    void pick_at(const QPointF& pos, bool committed) {
        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.5;
        const qreal rad = (std::min(width(), height()) - 12) * 0.5;
        const qreal dx = pos.x() - cx;
        const qreal dy = cy - pos.y();
        const qreal dist = std::hypot(dx, dy);
        if (dist > 0.5) {
            qreal angle = std::atan2(dy, dx);
            if (angle < 0.0) angle += 2.0 * kWheelPi;
            hue_ = std::clamp(angle / (2.0 * kWheelPi), 0.0, 0.9999);
        }
        sat_ = std::clamp(dist / rad, 0.0, 1.0);
        update();
        if (on_pick) {
            on_pick(QColor::fromHsvF(hue_, sat_, val_), committed);
        }
    }

    QImage disc_image_;
    double hue_ = 0.0;
    double sat_ = 1.0;
    double val_ = 1.0;
    bool dragging_ = false;
};

namespace {

int channel_to_4bit_step(int value) {
    return std::clamp(value / 16, 0, 15);
}

QColor snap_color_4bit(const QColor& col) {
    int r = channel_to_4bit_step(col.red()) * 17;
    int g = channel_to_4bit_step(col.green()) * 17;
    int b = channel_to_4bit_step(col.blue()) * 17;
    return QColor(r, g, b);
}

QVector<QColor> default_curated_swatches() {
    QVector<QColor> out;
    out.reserve(static_cast<qsizetype>(kCuratedHardwareSwatches.size()));
    for (auto hex : kCuratedHardwareSwatches) {
        out.push_back(QColor(QString::fromUtf8(hex.data(), static_cast<int>(hex.size()))));
    }
    return out;
}

}  // namespace

HardwareColorPicker::HardwareColorPicker(ColorDepth depth, QWidget* parent)
    : QWidget(parent), depth_(depth), swatches_(default_curated_swatches()) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    auto* top_row = new QHBoxLayout();
    top_row->setSpacing(10);

    preview_pill_ = new QWidget();
    preview_pill_->setFixedSize(40, 40);

    hex_edit_ = new QLineEdit("#FF0000");
    hex_edit_->setMaxLength(7);
    hex_edit_->setMaximumWidth(108);
    hex_edit_->setAlignment(Qt::AlignCenter);
    hex_edit_->setStyleSheet(
        "QLineEdit { font-family: 'JetBrains Mono', monospace; font-size: 13px; font-weight: 700; }");

    depth_caption_ = new QLabel();
    depth_caption_->setObjectName("Caption");
    depth_caption_->setWordWrap(true);

    top_row->addWidget(preview_pill_);
    top_row->addWidget(hex_edit_);
    top_row->addWidget(depth_caption_, 1);
    root->addLayout(top_row);

    grid_host_ = new QWidget();
    auto* flow = new FlowLayout(grid_host_, 0, 7, 7);
    Q_UNUSED(flow);
    root->addWidget(grid_host_);
    rebuild_swatch_grid();

    // Color wheel + brightness/value slider for arbitrary HSV probing
    wheel_host_ = new QWidget();
    auto* wl_row = new QHBoxLayout(wheel_host_);
    wl_row->setContentsMargins(0, 2, 0, 2);
    wl_row->setSpacing(14);
    wheel_ = new ColorWheelWidget(wheel_host_);
    wheel_->on_pick = [this](const QColor& raw, bool committed) {
        if (updating_) return;
        current_color_ = quantize(raw);
        sync_subwidgets();
        if (committed) {
            emit color_committed(current_color_);
        } else {
            emit color_changing(current_color_);
        }
    };
    wl_row->addWidget(wheel_);

    auto* val_col = new QVBoxLayout();
    val_col->setContentsMargins(0, 2, 0, 2);
    val_col->setSpacing(4);
    auto* val_cap = new QLabel("Level");
    val_cap->setObjectName("Caption");
    val_cap->setAlignment(Qt::AlignCenter);
    val_slider_ = new TapSeekSlider(Qt::Vertical);
    val_slider_->setRange(0, depth_ == ColorDepth::Nib4Bit ? 15 : 255);
    val_slider_->setFixedHeight(104);
    val_num_lbl_ = new QLabel("15");
    val_num_lbl_->setObjectName("Caption");
    val_num_lbl_->setAlignment(Qt::AlignCenter);
    val_col->addWidget(val_cap, 0, Qt::AlignHCenter);
    val_col->addWidget(val_slider_, 1, Qt::AlignHCenter);
    val_col->addWidget(val_num_lbl_, 0, Qt::AlignHCenter);
    wl_row->addLayout(val_col);
    wl_row->addStretch(1);
    root->addWidget(wheel_host_);

    auto apply_val_slider = [this](int val, bool committed) {
        double vfrac = static_cast<double>(val) /
                       static_cast<double>(depth_ == ColorDepth::Nib4Bit ? 15 : 255);
        QColor next = QColor::fromHsvF(
            wheel_ ? wheel_->hue()
                   : (current_color_.hsvHueF() >= 0.0 ? current_color_.hsvHueF() : 0.0),
            wheel_ ? wheel_->sat()
                   : (current_color_.value() > 0 ? current_color_.hsvSaturationF() : 0.0),
            std::clamp(vfrac, 0.0, 1.0));
        current_color_ = quantize(next);
        sync_subwidgets();
        if (committed) {
            emit color_committed(current_color_);
        } else {
            emit color_changing(current_color_);
        }
    };
    connect(val_slider_, &QSlider::valueChanged, this, [this, apply_val_slider](int val) {
        if (updating_) return;
        apply_val_slider(val, false);
    });
    connect(val_slider_, &QSlider::sliderReleased, this, [this, apply_val_slider]() {
        if (updating_) return;
        apply_val_slider(val_slider_->value(), true);
    });

    // Optional 4-bit hardware channel sliders (0..15) or 8-bit sliders (0..255)
    sliders_host_ = new QWidget();
    auto* ch_grid = new QGridLayout(sliders_host_);
    ch_grid->setContentsMargins(0, 2, 0, 0);
    ch_grid->setHorizontalSpacing(10);
    ch_grid->setVerticalSpacing(6);

    auto make_channel_row = [&](int row, const char* name, QSlider*& slider, QLabel*& val_lbl) {
        auto* lbl = new QLabel(name);
        lbl->setObjectName("Caption");
        lbl->setFixedWidth(18);
        slider = new TapSeekSlider(Qt::Horizontal);
        slider->setRange(0, depth_ == ColorDepth::Nib4Bit ? 15 : 255);
        val_lbl = new QLabel("0");
        val_lbl->setObjectName("Caption");
        val_lbl->setFixedWidth(28);
        val_lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        ch_grid->addWidget(lbl, row, 0);
        ch_grid->addWidget(slider, row, 1);
        ch_grid->addWidget(val_lbl, row, 2);

        connect(slider, &QSlider::valueChanged, this, [this](int) {
            if (updating_) return;
            emit_channel_change(false);
        });
        connect(slider, &QSlider::sliderReleased, this, [this]() {
            if (updating_) return;
            emit_channel_change(true);
        });
    };

    make_channel_row(0, "R", r_slider_, r_val_lbl_);
    make_channel_row(1, "G", g_slider_, g_val_lbl_);
    make_channel_row(2, "B", b_slider_, b_val_lbl_);
    ch_grid->setColumnStretch(1, 1);
    root->addWidget(sliders_host_);

    hw_readout_lbl_ = new QLabel();
    hw_readout_lbl_->setObjectName("Caption");
    hw_readout_lbl_->setWordWrap(true);
    hw_readout_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hw_readout_lbl_->setStyleSheet(
        "QLabel { font-family: 'JetBrains Mono', monospace; font-size: 11px; }");
    root->addWidget(hw_readout_lbl_);

    recorded_lbl_ = new QLabel();
    recorded_lbl_->setObjectName("Caption");
    recorded_lbl_->setWordWrap(true);
    recorded_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    recorded_lbl_->setVisible(false);
    recorded_lbl_->setStyleSheet(
        "QLabel { font-family: 'JetBrains Mono', monospace; font-size: 11px; }");
    root->addWidget(recorded_lbl_);

    overlay_note_ = new QLabel();
    overlay_note_->setObjectName("Caption");
    overlay_note_->setWordWrap(true);
    overlay_note_->setVisible(false);
    root->addWidget(overlay_note_);

    connect(hex_edit_, &QLineEdit::editingFinished, this, [this]() {
        if (updating_) return;
        auto norm = normalize_hex_color(hex_edit_->text().toStdString());
        if (!norm) {
            sync_subwidgets();
            return;
        }
        set_color(QColor(QString::fromStdString(*norm)));
        emit color_committed(current_color_);
    });

    set_depth(depth_);
    set_color(QColor("#ff0000"));
}

QColor HardwareColorPicker::quantize(const QColor& col) const {
    if (!col.isValid()) return QColor("#ff0000");
    QColor q = (depth_ == ColorDepth::Nib4Bit) ? snap_color_4bit(col) : col.toRgb();
    if (!free_rgb_enabled_ && !swatches_.isEmpty()) {
        QColor best = (depth_ == ColorDepth::Nib4Bit) ? snap_color_4bit(swatches_.front())
                                                      : swatches_.front().toRgb();
        long best_dist = std::numeric_limits<long>::max();
        for (const QColor& raw : swatches_) {
            QColor sw = (depth_ == ColorDepth::Nib4Bit) ? snap_color_4bit(raw) : raw.toRgb();
            long dr = sw.red() - q.red();
            long dg = sw.green() - q.green();
            long db = sw.blue() - q.blue();
            long dist = dr * dr + dg * dg + db * db;
            if (dist < best_dist) {
                best_dist = dist;
                best = sw;
            }
        }
        return best;
    }
    return q;
}

void HardwareColorPicker::set_depth(ColorDepth depth) {
    depth_ = depth;
    const int ch_max = (depth_ == ColorDepth::Nib4Bit) ? 15 : 255;
    updating_ = true;
    r_slider_->setRange(0, ch_max);
    g_slider_->setRange(0, ch_max);
    b_slider_->setRange(0, ch_max);
    if (val_slider_) val_slider_->setRange(0, ch_max);
    updating_ = false;
    if (!free_rgb_enabled_) {
        depth_caption_->setText(
            QString("Supported hardware colors (%1 swatches)").arg(swatches_.size()));
    } else {
        depth_caption_->setText(
            depth_ == ColorDepth::Nib4Bit
                ? "Color wheel & 4-bit channels (0..15/ch · 4,096 colors)"
                : "Color wheel & full 24-bit RGB palette");
    }
    set_color(current_color_);
}

void HardwareColorPicker::set_free_rgb_enabled(bool enabled) {
    free_rgb_enabled_ = enabled;
    if (wheel_host_) wheel_host_->setVisible(enabled);
    if (sliders_host_) sliders_host_->setVisible(enabled);
    if (hex_edit_) {
        hex_edit_->setReadOnly(!enabled);
        hex_edit_->setFocusPolicy(enabled ? Qt::StrongFocus : Qt::NoFocus);
    }
    set_depth(depth_);
}

void HardwareColorPicker::set_swatches(const QVector<QColor>& swatches) {
    swatches_ = swatches.isEmpty() ? default_curated_swatches() : swatches;
    rebuild_swatch_grid();
    if (!free_rgb_enabled_ && depth_caption_) {
        depth_caption_->setText(
            QString("Supported hardware colors (%1 swatches)").arg(swatches_.size()));
    }
    sync_subwidgets();
}

void HardwareColorPicker::rebuild_swatch_grid() {
    QLayout* flow = grid_host_->layout();
    while (flow && flow->count() > 0) {
        QLayoutItem* item = flow->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    swatch_buttons_.clear();

    const int tile_size = (swatches_.size() <= 12) ? 36 : 30;
    for (const QColor& raw : swatches_) {
        QColor qcol = quantize(raw);
        auto* btn = new SwatchTileButton(qcol, tile_size, grid_host_);
        connect(btn, &QAbstractButton::clicked, this, [this, qcol]() {
            set_color(qcol);
            emit color_committed(current_color_);
        });
        flow->addWidget(btn);
        swatch_buttons_.push_back(btn);
    }
}

void HardwareColorPicker::set_color(const QColor& color) {
    if (!color.isValid()) return;
    current_color_ = quantize(color);
    sync_subwidgets();
}

QColor HardwareColorPicker::color() const {
    return current_color_;
}

void HardwareColorPicker::set_hardware_slot(int slot) {
    int safe = std::clamp(slot, 0, 5);
    if (hw_slot_ == safe) return;
    hw_slot_ = safe;
    sync_subwidgets();
}

void HardwareColorPicker::set_recorded_summary(const QString& text) {
    if (!recorded_lbl_) return;
    recorded_lbl_->setText(text);
    recorded_lbl_->setVisible(!text.isEmpty());
}

void HardwareColorPicker::set_picker_enabled(bool enabled, const QString& note) {
    grid_host_->setEnabled(enabled);
    hex_edit_->setEnabled(enabled);
    if (wheel_host_) wheel_host_->setEnabled(enabled);
    if (wheel_) wheel_->setEnabled(enabled);
    if (val_slider_) val_slider_->setEnabled(enabled);
    if (sliders_host_) sliders_host_->setEnabled(enabled);
    r_slider_->setEnabled(enabled);
    g_slider_->setEnabled(enabled);
    b_slider_->setEnabled(enabled);
    if (overlay_note_) {
        overlay_note_->setText(note);
        overlay_note_->setVisible(!note.isEmpty());
    }
}

void HardwareColorPicker::emit_channel_change(bool committed) {
    if (depth_ == ColorDepth::Nib4Bit) {
        current_color_ = QColor(r_slider_->value() * 17,
                                g_slider_->value() * 17,
                                b_slider_->value() * 17);
    } else {
        current_color_ = QColor(r_slider_->value(), g_slider_->value(), b_slider_->value());
    }
    sync_subwidgets();
    if (committed) {
        emit color_committed(current_color_);
    } else {
        emit color_changing(current_color_);
    }
}

void HardwareColorPicker::sync_subwidgets() {
    updating_ = true;
    preview_pill_->setStyleSheet(QString(
        "background-color: %1; border: 1px solid rgba(255,255,255,0.20); border-radius: 14px;")
                                     .arg(current_color_.name(QColor::HexRgb)));
    hex_edit_->setText(current_color_.name(QColor::HexRgb).toUpper());

    if (depth_ == ColorDepth::Nib4Bit) {
        int rs = channel_to_4bit_step(current_color_.red());
        int gs = channel_to_4bit_step(current_color_.green());
        int bs = channel_to_4bit_step(current_color_.blue());
        r_slider_->setValue(rs);
        g_slider_->setValue(gs);
        b_slider_->setValue(bs);
        r_val_lbl_->setText(QString::number(rs));
        g_val_lbl_->setText(QString::number(gs));
        b_val_lbl_->setText(QString::number(bs));
    } else {
        r_slider_->setValue(current_color_.red());
        g_slider_->setValue(current_color_.green());
        b_slider_->setValue(current_color_.blue());
        r_val_lbl_->setText(QString::number(current_color_.red()));
        g_val_lbl_->setText(QString::number(current_color_.green()));
        b_val_lbl_->setText(QString::number(current_color_.blue()));
    }

    if (wheel_) wheel_->set_color(current_color_);
    if (val_slider_ && val_num_lbl_) {
        int vmax = (depth_ == ColorDepth::Nib4Bit) ? 15 : 255;
        int vcur = (depth_ == ColorDepth::Nib4Bit)
                       ? std::max({channel_to_4bit_step(current_color_.red()),
                                   channel_to_4bit_step(current_color_.green()),
                                   channel_to_4bit_step(current_color_.blue())})
                       : current_color_.value();
        val_slider_->setValue(std::clamp(vcur, 0, vmax));
        val_num_lbl_->setText(QString::number(std::clamp(vcur, 0, vmax)));
    }
    if (hw_readout_lbl_) {
        const std::string hex = current_color_.name(QColor::HexRgb).toStdString();
        if (depth_ == ColorDepth::Nib4Bit) {
            int rs = channel_to_4bit_step(current_color_.red());
            int gs = channel_to_4bit_step(current_color_.green());
            int bs = channel_to_4bit_step(current_color_.blue());
            std::string pkt = format_packet(encode_color(hw_slot_, hex));
            hw_readout_lbl_->setText(
                QString("Mouse takes (S%1): %2 · R=%3 G=%4 B=%5 · HID %6")
                    .arg(hw_slot_ + 1)
                    .arg(QString::fromStdString(hex).toUpper())
                    .arg(rs)
                    .arg(gs)
                    .arg(bs)
                    .arg(QString::fromStdString(pkt)));
        } else {
            hw_readout_lbl_->setText(
                QString("Mouse takes: %1 · R=%2 G=%3 B=%4")
                    .arg(QString::fromStdString(hex).toUpper())
                    .arg(current_color_.red())
                    .arg(current_color_.green())
                    .arg(current_color_.blue()));
        }
    }

    for (auto* btn : swatch_buttons_) {
        btn->set_selected(btn->swatch() == current_color_);
    }
    updating_ = false;
}

// -------------------- HardwareColorPopup --------------------

HardwareColorPopup::HardwareColorPopup(ColorDepth depth, QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setObjectName("HardwareColorPopup");

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);

    auto* card = new QFrame(this);
    card->setObjectName("M3DialogCard");
    auto* shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 8);
    shadow->setColor(QColor(0, 0, 0, 175));
    card->setGraphicsEffect(shadow);

    auto* cl = new QVBoxLayout(card);
    cl->setContentsMargins(16, 14, 16, 14);
    cl->setSpacing(10);

    title_lbl_ = new QLabel("Select Color");
    title_lbl_->setObjectName("SubHeading");
    cl->addWidget(title_lbl_);

    picker_ = new HardwareColorPicker(depth, card);
    picker_->setMinimumWidth(308);
    cl->addWidget(picker_);

    auto* done_row = new QHBoxLayout();
    done_row->addStretch(1);
    auto* done_btn = new QPushButton("Done");
    done_btn->setObjectName("TonalBtn");
    done_row->addWidget(done_btn);
    cl->addLayout(done_row);

    outer->addWidget(card);

    connect(picker_, &HardwareColorPicker::color_committed, this, &HardwareColorPopup::color_committed);
    connect(picker_, &HardwareColorPicker::color_changing, this, &HardwareColorPopup::color_committed);
    connect(done_btn, &QPushButton::clicked, this, &QWidget::hide);
}

void HardwareColorPopup::open_for(QWidget* anchor, const QString& title, const QColor& initial) {
    title_lbl_->setText(title);
    picker_->set_color(initial);
    adjustSize();
    if (anchor) {
        QPoint below = anchor->mapToGlobal(QPoint(0, anchor->height() + 6));
        QRect screen_geo = anchor->screen() ? anchor->screen()->availableGeometry()
                                            : QRect(0, 0, 1920, 1080);
        if (below.x() + width() > screen_geo.right() - 12) {
            below.setX(screen_geo.right() - width() - 12);
        }
        if (below.y() + height() > screen_geo.bottom() - 12) {
            below.setY(anchor->mapToGlobal(QPoint(0, -height() - 6)).y());
        }
        if (below.x() < screen_geo.left() + 12) below.setX(screen_geo.left() + 12);
        if (below.y() < screen_geo.top() + 12) below.setY(screen_geo.top() + 12);
        move(below);
    }
    show();
    raise();
}

void HardwareColorPopup::hideEvent(QHideEvent* event) {
    QFrame::hideEvent(event);
    emit closed();
}

}  // namespace phantom_air::gui
