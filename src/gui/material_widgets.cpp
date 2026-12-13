#include "material_widgets.hpp"

#include <QApplication>
#include <QEasingCurve>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

#include "theme.hpp"

namespace phantom_air::gui {

// -------------------- MaterialSwitch --------------------

MaterialSwitch::MaterialSwitch(const QString& text, QWidget* parent)
    : QAbstractButton(parent) {
    setText(text);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(text.isEmpty() ? QSizePolicy::Fixed : QSizePolicy::Preferred,
                  QSizePolicy::Fixed);

    anim_ = new QVariantAnimation(this);
    anim_->setDuration(150);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        progress_ = val.toReal();
        update();
    });
    connect(this, &QAbstractButton::toggled, this, &MaterialSwitch::animate_to);
}

QSize MaterialSwitch::minimumSizeHint() const {
    return sizeHint();
}

QSize MaterialSwitch::sizeHint() const {
    const int sw = 48;
    const int sh = 28;
    if (text().isEmpty()) return QSize(sw, sh);
    QFont f = font();
    if (f.pointSize() <= 0) f.setPixelSize(13);
    QFontMetrics fm(f);
    return QSize(fm.horizontalAdvance(text()) + 14 + sw, std::max(32, sh));
}

void MaterialSwitch::checkStateSet() {
    QAbstractButton::checkStateSet();
    if (signalsBlocked() || anim_->state() != QAbstractAnimation::Running) {
        anim_->stop();
        progress_ = isChecked() ? 1.0 : 0.0;
        update();
    }
}

void MaterialSwitch::nextCheckState() {
    QAbstractButton::nextCheckState();
}

void MaterialSwitch::animate_to(bool checked) {
    anim_->stop();
    anim_->setStartValue(progress_);
    anim_->setEndValue(checked ? 1.0 : 0.0);
    anim_->start();
}

void MaterialSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& pal = current_dynamic_palette();
    const double sw = 48.0;
    const double sh = 28.0;
    const double sy = (height() - sh) * 0.5;
    double sx = 0.0;

    if (!text().isEmpty()) {
        QFont f = font();
        f.setPixelSize(13);
        f.setWeight(QFont::Medium);
        p.setFont(f);
        p.setPen(isEnabled() ? pal.text : QColor("#575E6E"));
        QRectF txt_rect(0, 0, width() - sw - 12.0, height());
        p.drawText(txt_rect, Qt::AlignLeft | Qt::AlignVCenter, text());
        sx = width() - sw;
    }

    QRectF track(sx, sy, sw, sh);
    auto lerp = [](int a, int b, qreal t) -> int {
        return static_cast<int>(std::round(a + (b - a) * t));
    };

    QColor track_off = isEnabled() ? pal.dropdown_bg : pal.surface_low;
    QColor track_on = isEnabled() ? pal.primary : pal.surface_high;
    QColor track_col(
        lerp(track_off.red(), track_on.red(), progress_),
        lerp(track_off.green(), track_on.green(), progress_),
        lerp(track_off.blue(), track_on.blue(), progress_));

    p.setPen(Qt::NoPen);
    p.setBrush(track_col);
    p.drawRoundedRect(track, sh * 0.5, sh * 0.5);

    double r = 7.5 + progress_ * 2.5;
    double cx_off = sx + 14.0;
    double cx_on = sx + sw - 14.0;
    double cx = cx_off + (cx_on - cx_off) * progress_;
    double cy = track.center().y();

    QColor thumb_off = isEnabled() ? pal.text_muted : QColor("#575E6E");
    QColor thumb_on = pal.on_primary;
    QColor thumb_col(
        lerp(thumb_off.red(), thumb_on.red(), progress_),
        lerp(thumb_off.green(), thumb_on.green(), progress_),
        lerp(thumb_off.blue(), thumb_on.blue(), progress_));

    p.setBrush(thumb_col);
    p.drawEllipse(QPointF(cx, cy), r, r);

    if (progress_ > 0.65) {
        QColor check_col = pal.on_primary_container;
        check_col.setAlphaF((progress_ - 0.65) / 0.35);
        p.setPen(QPen(check_col, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath cp;
        cp.moveTo(cx - 3.6, cy + 0.3);
        cp.lineTo(cx - 0.9, cy + 3.0);
        cp.lineTo(cx + 3.8, cy - 2.6);
        p.drawPath(cp);
    }
}

// -------------------- NavRailButton --------------------

NavRailButton::NavRailButton(IconKind icon, const QString& label, QWidget* parent)
    : QAbstractButton(parent), icon_kind_(icon) {
    setText(label);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
}

void NavRailButton::set_compact_bar(bool horizontal) {
    horizontal_ = horizontal;
    updateGeometry();
    update();
}

void NavRailButton::set_paint_active_pill(bool enabled) {
    paint_active_pill_ = enabled;
    update();
}

QRectF NavRailButton::active_pill_local_rect() const {
    if (horizontal_) {
        return QRectF(4.0, 3.0, std::max(28.0, width() - 8.0), std::max(28.0, height() - 6.0));
    }
    return QRectF((width() - 54.0) * 0.5, 4.0, 54.0, 29.0);
}

QSize NavRailButton::sizeHint() const {
    return horizontal_ ? QSize(56, 40) : QSize(72, 56);
}

void NavRailButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& pal = current_dynamic_palette();
    const bool sel = isChecked();
    const bool hov = underMouse();
    const QColor fg = sel ? pal.on_primary_container : (hov ? pal.text : pal.text_muted);

    QRectF pill = active_pill_local_rect();
    if (horizontal_) {
        if ((paint_active_pill_ && sel) || (!sel && hov)) {
            p.setPen(Qt::NoPen);
            p.setBrush(sel ? pal.primary_container : pal.surface_high);
            p.drawRoundedRect(pill, 17.0, 17.0);
        }
        QIcon ic = make_icon(icon_kind_, fg, 18);
        p.drawPixmap(QPointF((width() - 18.0) * 0.5, (height() - 18.0) * 0.5), ic.pixmap(18, 18));
        return;
    }

    if ((paint_active_pill_ && sel) || (!sel && hov)) {
        p.setPen(Qt::NoPen);
        p.setBrush(sel ? pal.primary_container : pal.surface_high);
        p.drawRoundedRect(pill, 14.5, 14.5);
    }

    QIcon ic = make_icon(icon_kind_, fg, 18);
    p.drawPixmap(QPointF(pill.center().x() - 9.0, pill.center().y() - 9.0), ic.pixmap(18, 18));

    QFont f("Google Sans");
    f.setPixelSize(12);
    f.setWeight(sel ? QFont::Bold : QFont::Medium);
    p.setFont(f);
    p.setPen(sel ? pal.text : pal.text_muted);
    p.drawText(QRectF(0, 35.0, width(), 18.0), Qt::AlignCenter, text());
}

// -------------------- NavPillFrame --------------------

NavPillFrame::NavPillFrame(QWidget* parent) : QFrame(parent) {
    layout_ = new QBoxLayout(QBoxLayout::TopToBottom, this);
    layout_->setContentsMargins(8, 14, 8, 14);
    layout_->setSpacing(8);

    pill_anim_ = new QVariantAnimation(this);
    pill_anim_->setDuration(220);
    pill_anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(pill_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        const qreal t = val.toReal();
        current_rect_ = QRectF(
            start_rect_.x() + (end_rect_.x() - start_rect_.x()) * t,
            start_rect_.y() + (end_rect_.y() - start_rect_.y()) * t,
            start_rect_.width() + (end_rect_.width() - start_rect_.width()) * t,
            start_rect_.height() + (end_rect_.height() - start_rect_.height()) * t);
        update();
    });
}

void NavPillFrame::set_buttons(const QVector<NavRailButton*>& buttons) {
    buttons_ = buttons;
    for (auto* btn : buttons_) {
        if (!btn) continue;
        btn->set_paint_active_pill(false);
        layout_->addWidget(btn);
    }
    QTimer::singleShot(0, this, &NavPillFrame::sync_pill_immediate);
}

void NavPillFrame::set_horizontal(bool horizontal) {
    if (horizontal_ == horizontal) return;
    horizontal_ = horizontal;
    pill_anim_->stop();
    layout_->setDirection(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    if (horizontal) {
        layout_->setContentsMargins(10, 6, 10, 6);
        layout_->setSpacing(6);
    } else {
        layout_->setContentsMargins(8, 14, 8, 14);
        layout_->setSpacing(8);
    }
    for (auto* btn : buttons_) {
        if (btn) btn->set_compact_bar(horizontal);
    }
    updateGeometry();
    QTimer::singleShot(0, this, &NavPillFrame::sync_pill_immediate);
}

QRectF NavPillFrame::target_rect_for(int index) const {
    if (index < 0 || index >= buttons_.size() || !buttons_[index]) return QRectF();
    auto* btn = buttons_[index];
    if (btn->width() <= 0 || btn->height() <= 0) return QRectF();
    QRectF local = btn->active_pill_local_rect();
    QPoint tl = btn->mapTo(this, QPoint(0, 0));
    return local.translated(tl.x(), tl.y());
}

void NavPillFrame::sync_pill_immediate() {
    pill_anim_->stop();
    current_rect_ = target_rect_for(active_index_);
    start_rect_ = current_rect_;
    end_rect_ = current_rect_;
    update();
}

void NavPillFrame::set_active_index(int index, bool animate) {
    if (index < 0 || index >= buttons_.size()) return;
    active_index_ = index;
    QRectF target = target_rect_for(index);
    if (target.isEmpty() || !animate || !isVisible() || current_rect_.isEmpty()) {
        sync_pill_immediate();
        return;
    }
    pill_anim_->stop();
    start_rect_ = current_rect_;
    end_rect_ = target;
    pill_anim_->setStartValue(0.0);
    pill_anim_->setEndValue(1.0);
    pill_anim_->start();
}

void NavPillFrame::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    if (pill_anim_->state() != QAbstractAnimation::Running) {
        QTimer::singleShot(0, this, &NavPillFrame::sync_pill_immediate);
    }
}

void NavPillFrame::showEvent(QShowEvent* event) {
    QFrame::showEvent(event);
    QTimer::singleShot(0, this, &NavPillFrame::sync_pill_immediate);
}

void NavPillFrame::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    if (current_rect_.isEmpty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(current_dynamic_palette().primary_container);
    const qreal rad = horizontal_ ? 17.0 : 14.5;
    p.drawRoundedRect(current_rect_, rad, rad);
}

// -------------------- TapSeekSlider --------------------

TapSeekSlider::TapSeekSlider(Qt::Orientation orientation, QWidget* parent)
    : QSlider(orientation, parent) {
    setCursor(Qt::PointingHandCursor);
}

void TapSeekSlider::jump_to_pos(const QPointF& pos) {
    if (maximum() <= minimum()) return;
    if (orientation() == Qt::Horizontal) {
        const double usable = std::max(1.0, static_cast<double>(width() - 20));
        double norm = std::clamp((pos.x() - 10.0) / usable, 0.0, 1.0);
        int val = minimum() + static_cast<int>(std::llround(norm * (maximum() - minimum())));
        setSliderPosition(val);
        setValue(val);
    } else {
        const double usable = std::max(1.0, static_cast<double>(height() - 20));
        double norm = std::clamp(1.0 - (pos.y() - 10.0) / usable, 0.0, 1.0);
        int val = minimum() + static_cast<int>(std::llround(norm * (maximum() - minimum())));
        setSliderPosition(val);
        setValue(val);
    }
}

void TapSeekSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        setSliderDown(true);
        jump_to_pos(event->position());
        event->accept();
        return;
    }
    QSlider::mousePressEvent(event);
}

void TapSeekSlider::mouseMoveEvent(QMouseEvent* event) {
    if (isSliderDown() && (event->buttons() & Qt::LeftButton)) {
        jump_to_pos(event->position());
        event->accept();
        return;
    }
    QSlider::mouseMoveEvent(event);
}

// -------------------- MaterialDropdown --------------------

MaterialDropdown::MaterialDropdown(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    trigger_ = new QPushButton("Select...");
    trigger_->setObjectName("DropdownTrigger");
    trigger_->setCursor(Qt::PointingHandCursor);
    trigger_->setMinimumHeight(40);
    trigger_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    trigger_->setLayoutDirection(Qt::RightToLeft);
    trigger_->setIcon(make_icon(IconKind::Tune, QColor("#A8C7FA"), 14));
    lay->addWidget(trigger_);

    popup_ = new QWidget(this, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    popup_->setObjectName("DropdownPopupHost");
    popup_->setAttribute(Qt::WA_TranslucentBackground, true);
    popup_->setAutoFillBackground(false);
    auto* outer_pl = new QVBoxLayout(popup_);
    outer_pl->setContentsMargins(6, 6, 6, 8);
    outer_pl->setSpacing(0);

    popup_inner_ = new QFrame(popup_);
    popup_inner_->setObjectName("DropdownPopupInner");
    auto* shadow = new QGraphicsDropShadowEffect(popup_inner_);
    shadow->setBlurRadius(18);
    shadow->setOffset(0, 4);
    shadow->setColor(QColor(0, 0, 0, 115));
    popup_inner_->setGraphicsEffect(shadow);
    outer_pl->addWidget(popup_inner_);

    auto* pl = new QVBoxLayout(popup_inner_);
    pl->setContentsMargins(10, 10, 10, 10);
    pl->setSpacing(8);

    search_edit_ = new QLineEdit();
    search_edit_->setPlaceholderText(search_placeholder_);
    search_edit_->setClearButtonEnabled(true);
    search_edit_->installEventFilter(this);
    pl->addWidget(search_edit_);

    use_custom_btn_ = new QPushButton();
    use_custom_btn_->setObjectName("TonalBtn");
    use_custom_btn_->setVisible(false);
    pl->addWidget(use_custom_btn_);

    list_widget_ = new QListWidget();
    list_widget_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_widget_->setMinimumHeight(120);
    list_widget_->setMaximumHeight(280);
    pl->addWidget(list_widget_);

    connect(trigger_, &QPushButton::clicked, this, &MaterialDropdown::open_popup);
    connect(search_edit_, &QLineEdit::textChanged, this, &MaterialDropdown::rebuild_popup_list);

    connect(list_widget_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        int idx = item->data(Qt::UserRole).toInt();
        popup_->hide();
        custom_text_.clear();
        setCurrentIndex(idx);
        emit currentIndexChanged(idx);
    });

    connect(use_custom_btn_, &QPushButton::clicked, this, [this]() {
        custom_text_ = search_edit_->text().trimmed();
        popup_->hide();
        update_trigger_text();
        emit currentIndexChanged(current_index_);
    });
}

bool MaterialDropdown::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search_edit_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (list_widget_->count() > 0 && list_widget_->currentItem()) {
                int idx = list_widget_->currentItem()->data(Qt::UserRole).toInt();
                popup_->hide();
                custom_text_.clear();
                setCurrentIndex(idx);
                emit currentIndexChanged(idx);
                return true;
            }
            if (editable_ && !search_edit_->text().trimmed().isEmpty()) {
                use_custom_btn_->click();
                return true;
            }
        } else if (ke->key() == Qt::Key_Escape) {
            popup_->hide();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MaterialDropdown::clear() {
    items_.clear();
    current_index_ = -1;
    custom_text_.clear();
    update_trigger_text();
}

void MaterialDropdown::addItem(const QString& text, const QVariant& data) {
    items_.push_back({text, data});
    if (current_index_ < 0) {
        current_index_ = 0;
        update_trigger_text();
    }
}

void MaterialDropdown::addItems(const QStringList& texts) {
    for (const auto& t : texts) addItem(t);
}

void MaterialDropdown::setCurrentIndex(int index) {
    if (index < -1 || index >= count()) return;
    current_index_ = index;
    custom_text_.clear();
    update_trigger_text();
}

QString MaterialDropdown::currentText() const {
    if (editable_ && !custom_text_.isEmpty()) return custom_text_;
    if (current_index_ >= 0 && current_index_ < count()) return items_[current_index_].text;
    return "";
}

void MaterialDropdown::setCurrentText(const QString& text) {
    for (int i = 0; i < count(); ++i) {
        if (items_[i].text == text) {
            current_index_ = i;
            custom_text_.clear();
            update_trigger_text();
            return;
        }
    }
    if (editable_) {
        custom_text_ = text;
        update_trigger_text();
    }
}

QVariant MaterialDropdown::currentData() const {
    if (current_index_ >= 0 && current_index_ < count()) return items_[current_index_].data;
    return QVariant();
}

QVariant MaterialDropdown::itemData(int index) const {
    if (index >= 0 && index < count()) return items_[index].data;
    return QVariant();
}

void MaterialDropdown::setEditable(bool editable) {
    editable_ = editable;
}

void MaterialDropdown::setSearchPlaceholder(const QString& placeholder) {
    search_placeholder_ = placeholder;
    if (search_edit_) search_edit_->setPlaceholderText(placeholder);
}

QSize MaterialDropdown::sizeHint() const {
    const int mw = minimumWidth() > 0 ? minimumWidth() : 120;
    const int mxw = maximumWidth() < QWIDGETSIZE_MAX ? maximumWidth() : 420;
    QSize th = trigger_ ? trigger_->sizeHint() : QSize(120, 40);
    return QSize(std::clamp(std::max(mw, th.width() + 10), mw, mxw), std::max(40, th.height()));
}

QSize MaterialDropdown::minimumSizeHint() const {
    return sizeHint();
}

void MaterialDropdown::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update_trigger_text();
}

void MaterialDropdown::update_trigger_text() {
    const auto& pal = current_dynamic_palette();
    trigger_->setIcon(make_icon(IconKind::ChevronDown, pal.primary, 14));
    QFontMetrics fm(trigger_->font());
    int avail_w = std::max(minimumWidth(), trigger_->width());
    int max_px = std::max(72, avail_w - 46);
    QString raw = currentText().isEmpty() ? QStringLiteral("Select...") : currentText();
    trigger_->setText(fm.elidedText(raw, Qt::ElideRight, max_px));
    trigger_->setToolTip(raw);
    updateGeometry();
}

void MaterialDropdown::open_popup() {
    if (items_.isEmpty() && !editable_) return;
    const bool show_search = (count() > 5 || editable_);
    search_edit_->setVisible(show_search);
    search_edit_->blockSignals(true);
    search_edit_->clear();
    search_edit_->blockSignals(false);
    rebuild_popup_list("");

    int inner_w = std::max(width(), 220);
    int inner_h = std::min(340, (show_search ? 52 : 16) + std::max(2, std::min(8, count())) * 38 + 20);
    int pw = inner_w + 12;
    int ph = inner_h + 14;
    popup_->setFixedWidth(pw);
    popup_->resize(pw, ph);

    QPoint global_pos = mapToGlobal(QPoint(-6, height() - 2));
    if (auto* scr = QGuiApplication::screenAt(global_pos)) {
        QRect avail = scr->availableGeometry();
        if (global_pos.y() + ph > avail.bottom()) {
            global_pos.setY(std::max(avail.top() + 8, mapToGlobal(QPoint(-6, -ph + 2)).y()));
        }
        if (global_pos.x() + pw > avail.right()) {
            global_pos.setX(avail.right() - pw - 8);
        }
    }
    popup_->move(global_pos);
    popup_->show();
    if (show_search) search_edit_->setFocus();
}

void MaterialDropdown::rebuild_popup_list(const QString& filter) {
    list_widget_->clear();
    const QString needle = filter.trimmed();
    QListWidgetItem* to_select = nullptr;
    for (int i = 0; i < count(); ++i) {
        const auto& entry = items_[i];
        if (!needle.isEmpty() && !entry.text.contains(needle, Qt::CaseInsensitive)) continue;
        auto* item = new QListWidgetItem(entry.text);
        item->setData(Qt::UserRole, i);
        list_widget_->addItem(item);
        if (i == current_index_) to_select = item;
    }
    if (to_select) {
        list_widget_->setCurrentItem(to_select);
        list_widget_->scrollToItem(to_select);
    } else if (list_widget_->count() > 0) {
        list_widget_->setCurrentRow(0);
    }
    if (editable_ && !needle.isEmpty()) {
        use_custom_btn_->setText(QString("Use \"%1\"").arg(needle));
        use_custom_btn_->setVisible(true);
    } else {
        use_custom_btn_->setVisible(false);
    }
}

}  // namespace phantom_air::gui
