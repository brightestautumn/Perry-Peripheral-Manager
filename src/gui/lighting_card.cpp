#include "lighting_card.hpp"

#include <QPainter>
#include <QPainterPath>

#include <cmath>

#include "lighting_engine.hpp"
#include "phantom_air/protocol.hpp"

namespace phantom_air::gui {

namespace {

QString short_mode_tag(LightingMode m, bool custom_seq) {
    if (custom_seq) return "Custom Hardware Mode";
    switch (m) {
        case LightingMode::Off: return "Off";
        case LightingMode::DpiStatic: return "Active DPI Stage";
        case LightingMode::DpiBreathing: return "Active DPI Stages";
        case LightingMode::SingleStatic: return "Chosen Solid Color";
        case LightingMode::SingleBreathing: return "Single Color";
        case LightingMode::MonoWater: return "3 Dirs · 7 Colors";
        case LightingMode::CycleBreathing: return "1–7 Custom Colors";
        case LightingMode::FlowingWater: return "4 Dirs · 7 Colors";
        case LightingMode::Comet: return "3 Dirs · 7 Colors";
        case LightingMode::Neon: return "Smooth Spectrum";
        case LightingMode::Ambilight: return "Clockwise / CCW Wave";
        case LightingMode::Flicker: return "Rapid Alternate";
        case LightingMode::StarTrek: return "Fixed Blue & Cyan";
        case LightingMode::Ripple: return "Clockwise / CCW Pulse";
        case LightingMode::Enraptured: return "Stepped Spectrum";
        case LightingMode::Reactive: return "Native Click Flash";
        case LightingMode::CycleColor: return "1–7 Custom Colors";
    }
    return "Spectrum";
}

}  // namespace

LightingPreviewCard::LightingPreviewCard(LightingMode mode,
                                         bool is_custom_sequence,
                                         QWidget* parent)
    : QPushButton(parent),
      mode_(mode),
      is_custom_sequence_(is_custom_sequence) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumSize(116, 126);
}

QSize LightingPreviewCard::sizeHint() const {
    return QSize(156, 130);
}

void LightingPreviewCard::set_context(const Profile& profile,
                                      bool active,
                                      MouseFinish finish,
                                      bool connected) {
    preview_profile_ = profile;
    finish_ = finish;
    connected_ = connected;
    if (!is_custom_sequence_) {
        preview_profile_.lighting.mode = mode_;
        if (mode_ != LightingMode::Off && preview_profile_.lighting.brightness == 0) {
            preview_profile_.lighting.brightness = 5;
        }
    } else {
        auto m = preview_profile_.lighting.mode;
        if (m != LightingMode::CycleBreathing && m != LightingMode::FlowingWater &&
            m != LightingMode::MonoWater && m != LightingMode::Comet) {
            preview_profile_.lighting.mode = LightingMode::FlowingWater;
        }
        if (preview_profile_.lighting.brightness == 0) {
            preview_profile_.lighting.brightness = 5;
        }
    }
    setChecked(active);
    update();
}

void LightingPreviewCard::advance_frame(double elapsed_sec) {
    elapsed_sec_ = elapsed_sec;
    update();
}

void LightingPreviewCard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& pal = current_dynamic_palette();
    const bool active = isChecked();
    const bool hovered = underMouse();

    QRectF card_rect = QRectF(rect());
    QPainterPath outer;
    outer.addRoundedRect(card_rect, 16.0, 16.0);
    p.setClipPath(outer);

    QColor card_bg = active ? pal.primary_container : (hovered ? pal.dropdown_bg : pal.surface_high);
    p.fillRect(card_rect, card_bg);

    const double footer_h = 44.0;
    QRectF art_box(card_rect.left() + 4.0, card_rect.top() + 4.0,
                   card_rect.width() - 8.0, card_rect.height() - footer_h - 4.0);
    p.save();
    QPainterPath art_clip;
    art_clip.addRoundedRect(art_box, 12.0, 12.0);
    p.setClipPath(art_clip);
    p.fillRect(art_box, pal.surface_low);

    const auto& svg = shared_mouse_svg();
    const QRectF src_crop(42.0, -6.0, 563.0, 385.0);
    double scale = std::min(art_box.width() / src_crop.width(),
                            art_box.height() / src_crop.height());
    double draw_w = src_crop.width() * scale;
    double draw_h = src_crop.height() * scale;
    double dx = art_box.center().x() - draw_w * 0.5 - src_crop.x() * scale;
    double dy = art_box.center().y() - draw_h * 0.5 - src_crop.y() * scale;

    p.translate(dx, dy);
    p.scale(scale, scale);

    double click_age = (preview_profile_.lighting.mode == LightingMode::Reactive)
                           ? std::fmod(elapsed_sec_, 1.6)
                           : -1.0;
    BulbPair bulbs = evaluate_two_bulbs(elapsed_sec_, preview_profile_.lighting,
                                        preview_profile_.dpi_stages,
                                        preview_profile_.active_dpi_stage, click_age);
    const QColor st_col(QString::fromStdString(
        preview_profile_.dpi_stages[static_cast<std::size_t>(preview_profile_.active_dpi_stage)].color));
    paint_two_bulb_top_chambers(p, svg, bulbs, preview_profile_.lighting.brightness,
                                st_col, finish_, connected_, false);
    p.restore();

    QRectF footer(card_rect.left(), card_rect.bottom() - footer_h, card_rect.width(), footer_h);
    QString title = is_custom_sequence_
                        ? QStringLiteral("Custom")
                        : [&]() {
                              auto lbl = lighting_label(mode_);
                              return QString::fromUtf8(lbl.data(), static_cast<int>(lbl.size()));
                          }();
    QString tag = short_mode_tag(mode_, is_custom_sequence_);

    QFont tf(font().family());
    tf.setPixelSize(13);
    tf.setWeight(QFont::Bold);
    p.setFont(tf);
    QFontMetrics fm(tf);
    QString elided = fm.elidedText(title, Qt::ElideRight, static_cast<int>(footer.width()) - 22);
    p.setPen(active ? pal.on_primary_container : pal.text);
    p.drawText(footer.adjusted(11, 3, -10, -18), Qt::AlignLeft | Qt::AlignVCenter, elided);

    QFont mf(font().family());
    mf.setPixelSize(12);
    mf.setWeight(QFont::Medium);
    p.setFont(mf);
    p.setPen(active ? pal.primary : pal.text_muted);
    p.drawText(footer.adjusted(11, 20, -10, -3), Qt::AlignLeft | Qt::AlignVCenter, tag);
}

}  // namespace phantom_air::gui
