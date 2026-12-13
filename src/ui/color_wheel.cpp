#include "perry_ui/color_wheel.hpp"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

#include "perry_ui/icons.hpp"
#include "perry_ui/theme.hpp"
#include "perry_ui/widgets.hpp"

namespace perry::ui {

namespace {

int quantize_channel_4bit(int v) {
    int nib = std::clamp((v + 8) / 17, 0, 15);
    return nib * 17;
}

QColor quantize_for_range(const QColor& raw, const perry::sdk::LightingColorRange& range) {
    if (range.kind == perry::sdk::ColorRangeKind::Monochrome) {
        int luma = qGray(raw.rgb());
        return QColor(luma, luma, luma);
    }
    if (range.kind == perry::sdk::ColorRangeKind::IndexedPalette && !range.indexed_stops.empty()) {
        int best_dist = std::numeric_limits<int>::max();
        QColor best = raw;
        for (const auto& hex : range.indexed_stops) {
            QColor c(QString::fromStdString(hex));
            if (!c.isValid()) continue;
            int dr = c.red() - raw.red();
            int dg = c.green() - raw.green();
            int db = c.blue() - raw.blue();
            int dist = dr * dr + dg * dg + db * db;
            if (dist < best_dist) {
                best_dist = dist;
                best = c;
            }
        }
        return best;
    }
    if (range.kind == perry::sdk::ColorRangeKind::Rgb4Bit) {
        return QColor(quantize_channel_4bit(raw.red()),
                      quantize_channel_4bit(raw.green()),
                      quantize_channel_4bit(raw.blue()));
    }
    return raw;
}

}  // namespace

ColorWheelWidget::ColorWheelWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(200, 200);
    setCursor(Qt::CrossCursor);
}

void ColorWheelWidget::set_color_range(const perry::sdk::LightingColorRange& range) {
    range_ = range;
    set_color(quantize_for_range(color_, range_));
    update();
}

void ColorWheelWidget::set_color(const QColor& c) {
    if (!c.isValid()) return;
    color_ = quantize_for_range(c, range_);
    value_255_ = std::max(32, color_.value());
    update();
}

void ColorWheelWidget::rebuild_wheel_cache() {
    const int side = std::min(width(), height()) - 8;
    if (side <= 16 || side == cached_diam_) return;
    cached_diam_ = side;
    wheel_cache_ = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
    wheel_cache_.fill(Qt::transparent);

    const double r = side / 2.0;
    constexpr double kTwoPi = 6.283185307179586;

    for (int y = 0; y < side; ++y) {
        auto* row = reinterpret_cast<QRgb*>(wheel_cache_.scanLine(y));
        const double dy = (y + 0.5) - r;
        for (int x = 0; x < side; ++x) {
            const double dx = (x + 0.5) - r;
            const double dist = std::hypot(dx, dy);
            if (dist > r) {
                row[x] = 0;
                continue;
            }
            const double sat = std::clamp(dist / r, 0.0, 1.0);
            double ang = std::atan2(-dy, dx);
            if (ang < 0.0) ang += kTwoPi;
            const double hue = ang / kTwoPi;
            QColor pix = QColor::fromHsvF(hue, sat, 1.0);
            if (r - dist < 1.2) {
                int alpha = static_cast<int>(std::clamp((r - dist) / 1.2, 0.0, 1.0) * 255.0);
                pix.setAlpha(alpha);
            }
            row[x] = pix.rgba();
        }
    }
}

void ColorWheelWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    rebuild_wheel_cache();
    if (wheel_cache_.isNull()) return;

    const int ox = (width() - wheel_cache_.width()) / 2;
    const int oy = (height() - wheel_cache_.height()) / 2;
    p.drawImage(ox, oy, wheel_cache_);

    const double r = wheel_cache_.width() / 2.0;
    const QPointF center(ox + r, oy + r);
    Q_UNUSED(pal);

    // Draw handle at current color H/S
    float h = 0.f, s = 0.f, v = 0.f;
    color_.getHsvF(&h, &s, &v);
    if (h < 0.f) h = 0.f;
    constexpr double kTwoPi = 6.283185307179586;
    const double rad = h * kTwoPi;
    const double hr = s * r;
    const QPointF hp(center.x() + std::cos(rad) * hr, center.y() - std::sin(rad) * hr);

    p.setPen(QPen(QColor("#FFFFFF"), 2.4));
    p.setBrush(color_);
    p.drawEllipse(hp, 7.5, 7.5);
    p.setPen(QPen(QColor("#0B0D12"), 1.0));
    p.drawEllipse(hp, 8.2, 8.2);
}

void ColorWheelWidget::update_from_pos(const QPointF& pos) {
    const int side = std::min(width(), height()) - 8;
    if (side <= 16) return;
    const double r = side / 2.0;
    const QPointF center(width() / 2.0, height() / 2.0);
    const double dx = pos.x() - center.x();
    const double dy = pos.y() - center.y();
    const double sat = std::clamp(std::hypot(dx, dy) / r, 0.0, 1.0);
    constexpr double kTwoPi = 6.283185307179586;
    double ang = std::atan2(-dy, dx);
    if (ang < 0.0) ang += kTwoPi;
    double hue = ang / kTwoPi;

    QColor raw = QColor::fromHsvF(hue, sat, value_255_ / 255.0);
    QColor q = quantize_for_range(raw, range_);
    if (q != color_) {
        color_ = q;
        update();
        emit color_picked(color_);
    }
}

void ColorWheelWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
        update_from_pos(event->position());
    }
}

void ColorWheelWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) update_from_pos(event->position());
}

void ColorWheelWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) dragging_ = false;
}

// ---------------------------------------------------------------------------
// CustomPaletteWidget — Material 3 Expressive slot strip (variable count N)
// ---------------------------------------------------------------------------

namespace {

class PaletteSlotChip final : public QWidget {
public:
    PaletteSlotChip(int index,
                    const QColor& swatch,
                    bool included,
                    bool selected,
                    std::function<void()> on_select,
                    std::function<void()> on_toggle,
                    QWidget* parent = nullptr)
        : QWidget(parent),
          index_(index),
          swatch_(swatch),
          included_(included),
          selected_(selected),
          on_select_(std::move(on_select)),
          on_toggle_(std::move(on_toggle)) {
        setFixedSize(54, 40);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& pal = current_dynamic_palette();

        QRectF card = rect().adjusted(1.5, 1.5, -1.5, -1.5);
        p.setBrush(selected_ ? pal.primary_container : pal.surface_high);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(card, 12, 12);

        // Toggle pill (left small circle/check) — pure borderless M3 token
        QRectF tog(card.left() + 6, card.center().y() - 6, 12, 12);
        p.setBrush(included_ ? pal.primary : pal.surface_low);
        p.setPen(Qt::NoPen);
        p.drawEllipse(tog);
        if (included_) {
            p.setPen(QPen(pal.on_primary, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(tog.left() + 3.0, tog.center().y()),
                       QPointF(tog.center().x() - 0.5, tog.bottom() - 3.2));
            p.drawLine(QPointF(tog.center().x() - 0.5, tog.bottom() - 3.2),
                       QPointF(tog.right() - 2.8, tog.top() + 3.2));
        }

        // Swatch color pill on right (borderless)
        QRectF sw(tog.right() + 5, card.top() + 5, card.right() - (tog.right() + 10),
                  card.height() - 10);
        QColor fill = included_ ? swatch_ : swatch_.darker(190);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(sw, 7, 7);

        const int lum = qGray(fill.rgb());
        p.setPen(lum > 145 ? QColor("#0B0D12") : QColor("#FFFFFF"));
        QFont f = font();
        f.setPointSize(9);
        f.setWeight(QFont::Bold);
        p.setFont(f);
        p.drawText(sw, Qt::AlignCenter, QString::number(index_ + 1));
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        if (event->position().x() <= 21.0) {
            if (on_toggle_) on_toggle_();
        } else {
            if (on_select_) on_select_();
        }
    }

private:
    int index_;
    QColor swatch_;
    bool included_;
    bool selected_;
    std::function<void()> on_select_;
    std::function<void()> on_toggle_;
};

}  // namespace

CustomPaletteWidget::CustomPaletteWidget(QWidget* parent) : QWidget(parent) {
    row_layout_ = new QHBoxLayout(this);
    row_layout_->setContentsMargins(0, 0, 0, 0);
    row_layout_->setSpacing(8);
}

void CustomPaletteWidget::set_palette_config(const std::vector<std::string>& colors,
                                               std::uint32_t enabled_mask,
                                               int active_slot,
                                               bool variable_size,
                                               int min_slots,
                                               int max_slots) {
    colors_ = colors;
    mask_ = enabled_mask;
    active_slot_ = active_slot;
    variable_size_ = variable_size;
    min_slots_ = min_slots;
    max_slots_ = max_slots;
    rebuild_chips();
}

void CustomPaletteWidget::rebuild_chips() {
    while (QLayoutItem* item = row_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }

    auto* wrap = new QWidget(this);
    auto* flow = new FlowLayout(wrap, 0, 8, 8);
    for (int i = 0; i < static_cast<int>(colors_.size()); ++i) {
        QColor col(QString::fromStdString(colors_[static_cast<std::size_t>(i)]));
        if (!col.isValid()) col = QColor("#8AB4F8");
        bool inc = (i < 32) ? ((mask_ & (1U << i)) != 0U) : true;
        auto* chip = new PaletteSlotChip(
            i, col, inc, i == active_slot_,
            [this, i]() { emit slot_selected(i); },
            [this, i, inc]() { emit slot_toggled(i, !inc); },
            wrap);
        flow->addWidget(chip);
    }

    if (variable_size_) {
        if (static_cast<int>(colors_.size()) < max_slots_) {
            auto* add_b = new QPushButton("+");
            add_b->setFixedSize(36, 40);
            add_b->setToolTip("Add palette entry");
            add_b->setCursor(Qt::PointingHandCursor);
            connect(add_b, &QPushButton::clicked, this, &CustomPaletteWidget::add_slot_requested);
            flow->addWidget(add_b);
        }
        if (static_cast<int>(colors_.size()) > min_slots_) {
            auto* rem_b = new QPushButton("−");
            rem_b->setFixedSize(36, 40);
            rem_b->setToolTip("Remove last palette entry");
            rem_b->setCursor(Qt::PointingHandCursor);
            connect(rem_b, &QPushButton::clicked, this,
                    &CustomPaletteWidget::remove_slot_requested);
            flow->addWidget(rem_b);
        }
    }

    row_layout_->addWidget(wrap, 1);
}

// ---------------------------------------------------------------------------
// PerryColorWheelPanel — Large Wheel + vertical Level & Speed + custom entries
// ---------------------------------------------------------------------------

PerryColorWheelPanel::PerryColorWheelPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    // Header bar: live swatch + hex readout + range label | top-right Color Preset dropdown
    auto* head = new QHBoxLayout();
    head->setSpacing(8);
    header_swatch_ = new QWidget();
    header_swatch_->setFixedSize(28, 28);
    hex_pill_ = new QLabel("#0077FF");
    hex_pill_->setObjectName("StatusPill");
    range_caption_ = new QLabel("24-bit RGB");
    range_caption_->setObjectName("Caption");
    head->addWidget(header_swatch_);
    head->addWidget(hex_pill_);
    head->addWidget(range_caption_, 1);

    preset_host_ = new QWidget();
    auto* prl = new QHBoxLayout(preset_host_);
    prl->setContentsMargins(0, 0, 0, 0);
    prl->setSpacing(6);
    preset_dd_ = new MaterialDropdown();
    preset_dd_->setSearchPlaceholder("Search color presets...");
    preset_dd_->addItem("Color Presets", "");
    save_preset_btn_ = new QPushButton("+ Save");
    save_preset_btn_->setObjectName("TonalBtn");
    save_preset_btn_->setCursor(Qt::PointingHandCursor);
    save_preset_btn_->setToolTip("Save current color & palette as preset for this device");
    del_preset_btn_ = new QPushButton();
    del_preset_btn_->setObjectName("GhostBtn");
    del_preset_btn_->setFixedSize(32, 32);
    del_preset_btn_->setIcon(make_icon(IconKind::Delete, current_dynamic_palette().error_text, 15));
    del_preset_btn_->setToolTip("Delete selected custom preset");
    del_preset_btn_->setCursor(Qt::PointingHandCursor);
    del_preset_btn_->setVisible(false);
    prl->addWidget(preset_dd_);
    prl->addWidget(save_preset_btn_);
    prl->addWidget(del_preset_btn_);
    preset_host_->setVisible(false);
    head->addWidget(preset_host_);

    root->addLayout(head);

    // Main horizontal row: Wheel | Vertical Level | Vertical Speed | Quick/Indexed Stops
    auto* body = new QHBoxLayout();
    body->setSpacing(9);

    wheel_ = new ColorWheelWidget();
    wheel_->setMinimumSize(192, 192);
    body->addWidget(wheel_, 0, Qt::AlignCenter);

    // Vertical Level column
    level_col_ = new QWidget();
    auto* lcl = new QVBoxLayout(level_col_);
    lcl->setContentsMargins(2, 4, 2, 4);
    lcl->setSpacing(4);
    auto* l_lbl = new QLabel("Level");
    l_lbl->setObjectName("Caption");
    l_lbl->setAlignment(Qt::AlignCenter);
    level_slider_ = new TapSeekSlider(Qt::Vertical);
    level_slider_->setRange(0, 7);
    level_slider_->setValue(6);
    level_slider_->setMinimumHeight(168);
    level_val_ = new QLabel("6");
    level_val_->setAlignment(Qt::AlignCenter);
    lcl->addWidget(l_lbl);
    lcl->addWidget(level_slider_, 1, Qt::AlignHCenter);
    lcl->addWidget(level_val_);
    body->addWidget(level_col_);

    // Vertical Speed column side-by-side with Level
    speed_col_ = new QWidget();
    auto* scl = new QVBoxLayout(speed_col_);
    scl->setContentsMargins(2, 4, 2, 4);
    scl->setSpacing(4);
    auto* s_lbl = new QLabel("Speed");
    s_lbl->setObjectName("Caption");
    s_lbl->setAlignment(Qt::AlignCenter);
    speed_slider_ = new TapSeekSlider(Qt::Vertical);
    speed_slider_->setRange(0, 5);
    speed_slider_->setValue(3);
    speed_slider_->setMinimumHeight(168);
    speed_val_ = new QLabel("3");
    speed_val_->setAlignment(Qt::AlignCenter);
    scl->addWidget(s_lbl);
    scl->addWidget(speed_slider_, 1, Qt::AlignHCenter);
    scl->addWidget(speed_val_);
    body->addWidget(speed_col_);

    quick_stops_host_ = new QWidget();
    quick_stops_host_->setVisible(false);
    quick_stops_host_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* qfl = new FlowLayout(quick_stops_host_, 2, 5, 6);
    quick_stops_host_->setLayout(qfl);
    body->addWidget(quick_stops_host_, 1);

    root->addLayout(body);

    readout_label_ = new QLabel();
    readout_label_->setObjectName("Caption");
    readout_label_->setStyleSheet("font-family: monospace;");
    readout_label_->setVisible(false);
    root->addWidget(readout_label_);

    connect(wheel_, &ColorWheelWidget::color_picked, this, [this](const QColor& c) {
        if (updating_) return;
        current_ = c;
        update_readout();
        emit color_changed(current_);
    });
    connect(level_slider_, &QSlider::valueChanged, this, [this](int val) {
        level_val_->setText(QString::number(val));
        if (!updating_) emit level_changed(val);
    });
    connect(speed_slider_, &QSlider::valueChanged, this, [this](int val) {
        speed_val_->setText(QString::number(val));
        if (!updating_) emit speed_changed(val);
    });
    connect(preset_dd_, &MaterialDropdown::currentIndexChanged, this, [this](int idx) {
        if (preset_updating_ || idx < 0) return;
        std::string pid = preset_dd_->itemData(idx).toString().toStdString();
        bool custom = false;
        for (const auto& cp : presets_) {
            if (cp.id == pid && !cp.builtin) custom = true;
        }
        del_preset_btn_->setVisible(custom);
        if (!pid.empty()) emit preset_selected(pid);
    });
    connect(save_preset_btn_, &QPushButton::clicked, this,
            [this]() { emit save_preset_requested(); });
    connect(del_preset_btn_, &QPushButton::clicked, this, [this]() {
        std::string pid = preset_dd_->currentData().toString().toStdString();
        if (!pid.empty()) emit delete_preset_requested(pid);
    });
}

void PerryColorWheelPanel::set_descriptor(const perry::sdk::LightingColorRange& range,
                                          int min_level,
                                          int max_level,
                                          int min_speed,
                                          int max_speed,
                                          bool show_speed) {
    range_ = range;
    wheel_->setVisible(range_.supports_wheel &&
                       range_.kind != perry::sdk::ColorRangeKind::Monochrome);
    wheel_->set_color_range(range_);
    range_caption_->setText(QString::fromStdString(range_.range_label));

    updating_ = true;
    level_slider_->setRange(min_level, max_level);
    speed_slider_->setRange(min_speed, max_speed);
    speed_col_->setVisible(show_speed);
    updating_ = false;

    if (!range_.indexed_stops.empty()) {
        QVector<QColor> qv;
        for (const auto& s : range_.indexed_stops) {
            QColor c(QString::fromStdString(s));
            if (c.isValid()) qv.push_back(c);
        }
        set_indexed_or_quick_stops(qv);
    } else {
        set_indexed_or_quick_stops({});
    }
    update_readout();
}

void PerryColorWheelPanel::set_indexed_or_quick_stops(const QVector<QColor>& stops) {
    auto* lay = static_cast<FlowLayout*>(quick_stops_host_->layout());
    while (QLayoutItem* item = lay->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }
    quick_stops_host_->setVisible(!stops.isEmpty());
    for (const QColor& c : stops) {
        auto* btn = new QPushButton();
        btn->setFixedSize(26, 26);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(c.name(QColor::HexRgb).toUpper());
        btn->setStyleSheet(QString("background-color: %1; border-radius: 8px; border: none;")
                               .arg(c.name()));
        connect(btn, &QPushButton::clicked, this, [this, c]() {
            current_ = quantize_for_range(c, range_);
            wheel_->set_color(current_);
            update_readout();
            emit color_changed(current_);
        });
        lay->addWidget(btn);
    }
}

void PerryColorWheelPanel::set_show_presets(bool show) {
    if (preset_host_) preset_host_->setVisible(show);
}

void PerryColorWheelPanel::set_presets(const std::vector<perry::sdk::ColorPreset>& presets,
                                       const std::string& active_preset_id) {
    presets_ = presets;
    if (!preset_dd_ || !preset_host_) return;
    preset_updating_ = true;
    preset_dd_->clear();
    preset_dd_->addItem("Color Presets", "");
    int sel = 0;
    bool sel_custom = false;
    for (int i = 0; i < static_cast<int>(presets_.size()); ++i) {
        const auto& cp = presets_[static_cast<std::size_t>(i)];
        preset_dd_->addItem(QString::fromStdString(cp.name), QString::fromStdString(cp.id));
        if (!active_preset_id.empty() && cp.id == active_preset_id) {
            sel = i + 1;
            sel_custom = !cp.builtin;
        }
    }
    preset_dd_->setCurrentIndex(sel);
    del_preset_btn_->setVisible(sel_custom);
    preset_host_->setVisible(true);
    preset_updating_ = false;
}

void PerryColorWheelPanel::set_state(const QColor& color,
                                     int level,
                                     int speed,
                                     const QString& readout_text) {
    updating_ = true;
    if (color.isValid()) {
        current_ = quantize_for_range(color, range_);
        wheel_->set_color(current_);
    }
    level_slider_->setValue(std::clamp(level, level_slider_->minimum(), level_slider_->maximum()));
    level_val_->setText(QString::number(level_slider_->value()));
    speed_slider_->setValue(std::clamp(speed, speed_slider_->minimum(), speed_slider_->maximum()));
    speed_val_->setText(QString::number(speed_slider_->value()));
    readout_label_->setText(readout_text);
    readout_label_->setVisible(!readout_text.isEmpty());
    updating_ = false;
    update_readout();
}

void PerryColorWheelPanel::update_readout() {
    header_swatch_->setStyleSheet(
        QString("background-color: %1; border-radius: 9px; border: none;")
            .arg(current_.name()));
    hex_pill_->setText(current_.name(QColor::HexRgb).toUpper());
}

}  // namespace perry::ui
