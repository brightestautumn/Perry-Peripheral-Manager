#include "perry_ui/widgets.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "perry_ui/theme.hpp"

namespace perry::ui {

MaterialSwitch::MaterialSwitch(const QString& text, QWidget* parent) : QAbstractButton(parent) {
    setText(text);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    progress_ = isChecked() ? 1.0 : 0.0;
    anim_ = new QVariantAnimation(this);
    anim_->setDuration(150);
    anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        progress_ = v.toReal();
        update();
    });
}

QSize MaterialSwitch::sizeHint() const {
    const int text_w = text().isEmpty() ? 0 : (fontMetrics().horizontalAdvance(text()) + 12);
    return QSize(46 + text_w, 28);
}

QSize MaterialSwitch::minimumSizeHint() const {
    return sizeHint();
}

void MaterialSwitch::checkStateSet() {
    QAbstractButton::checkStateSet();
    animate_to(isChecked());
}

void MaterialSwitch::nextCheckState() {
    QAbstractButton::nextCheckState();
    animate_to(isChecked());
}

void MaterialSwitch::animate_to(bool checked) {
    qreal target = checked ? 1.0 : 0.0;
    if (std::abs(progress_ - target) < 0.01) {
        progress_ = target;
        update();
        return;
    }
    anim_->stop();
    anim_->setStartValue(progress_);
    anim_->setEndValue(target);
    anim_->start();
}

void MaterialSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    const int track_w = 44;
    const int track_h = 24;
    const int y = (height() - track_h) / 2;
    QRectF track(0, y, track_w, track_h);

    QColor track_bg = isChecked() ? pal.primary : pal.surface_highest;
    p.setBrush(track_bg);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(track, track_h / 2.0, track_h / 2.0);

    const qreal thumb_r = isChecked() ? 9.5 : 8.0;
    const qreal cx = (track_h / 2.0) + progress_ * (track_w - track_h);
    const qreal cy = y + track_h / 2.0;
    p.setBrush(isChecked() ? pal.on_primary : pal.text_muted);
    p.drawEllipse(QPointF(cx, cy), thumb_r, thumb_r);

    if (!text().isEmpty()) {
        p.setPen(isEnabled() ? pal.text : pal.text_muted);
        p.drawText(QRect(track_w + 10, 0, width() - track_w - 10, height()),
                   Qt::AlignVCenter | Qt::AlignLeft, text());
    }
}

NavRailButton::NavRailButton(IconKind icon, const QString& label, QWidget* parent)
    : QAbstractButton(parent), icon_kind_(icon) {
    setText(label);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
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
    // Metrolist / Material 3 Expressive NavigationRail indicator: centered 56x32 capsule behind icon
    const double pw = 56.0;
    const double ph = 32.0;
    return QRectF((width() - pw) / 2.0, 8.0, pw, ph);
}

QSize NavRailButton::sizeHint() const {
    return QSize(88, 64);
}

void NavRailButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    const bool active = isChecked();
    QRectF ind = active_pill_local_rect();
    if (paint_active_pill_ && active) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.primary_container);
        p.drawRoundedRect(ind, 16.0, 16.0);
    } else if (underMouse() && !active) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.surface_high);
        p.drawRoundedRect(ind, 16.0, 16.0);
    }

    QColor fg = active ? pal.on_primary_container : (underMouse() ? pal.text : pal.text_muted);
    QIcon ic = make_icon(icon_kind_, fg, 20);
    ic.paint(&p, static_cast<int>(ind.center().x() - 10), static_cast<int>(ind.center().y() - 10),
             20, 20);
    QFont f = font();
    f.setPointSize(9);
    f.setWeight(active ? QFont::DemiBold : QFont::Medium);
    p.setFont(f);
    p.setPen(active ? pal.text : (underMouse() ? pal.text : pal.text_muted));
    p.drawText(QRect(2, static_cast<int>(ind.bottom()) + 4, width() - 4, 16), Qt::AlignCenter,
               text());
}

NavPillFrame::NavPillFrame(QWidget* parent) : QFrame(parent) {
    layout_ = new QBoxLayout(QBoxLayout::TopToBottom, this);
    layout_->setContentsMargins(6, 12, 6, 12);
    layout_->setSpacing(8);
    pill_anim_ = new QVariantAnimation(this);
    pill_anim_->setDuration(180);
    pill_anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(pill_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        qreal t = v.toReal();
        current_rect_ = QRectF(
            start_rect_.x() + (end_rect_.x() - start_rect_.x()) * t,
            start_rect_.y() + (end_rect_.y() - start_rect_.y()) * t,
            start_rect_.width() + (end_rect_.width() - start_rect_.width()) * t,
            start_rect_.height() + (end_rect_.height() - start_rect_.height()) * t);
        update();
    });
}

void NavPillFrame::set_buttons(const QVector<NavRailButton*>& buttons) {
    while (QLayoutItem* item = layout_->takeAt(0)) {
        delete item;
    }
    buttons_ = buttons;
    for (auto* b : buttons_) {
        b->setParent(this);
        b->set_paint_active_pill(false);
        b->set_compact_bar(false);
        layout_->addWidget(b);
    }
    layout_->addStretch(1);
    sync_pill_immediate();
}

void NavPillFrame::set_horizontal(bool horizontal) {
    // Keep persistent fixed-width left Navigation Rail (Metrolist style) that never squishes
    Q_UNUSED(horizontal);
    horizontal_ = false;
}

void NavPillFrame::set_active_index(int index, bool animate) {
    active_index_ = index;
    QRectF target = target_rect_for(index);
    if (!target.isValid()) {
        current_rect_ = QRectF();
        update();
        return;
    }
    if (!animate || !current_rect_.isValid()) {
        current_rect_ = target;
        update();
        return;
    }
    pill_anim_->stop();
    start_rect_ = current_rect_;
    end_rect_ = target;
    pill_anim_->setStartValue(0.0);
    pill_anim_->setEndValue(1.0);
    pill_anim_->start();
}

QRectF NavPillFrame::target_rect_for(int index) const {
    if (index < 0 || index >= buttons_.size()) return QRectF();
    NavRailButton* btn = buttons_[index];
    if (!btn || !btn->isVisible()) return QRectF();
    QRectF local = btn->active_pill_local_rect();
    return local.translated(btn->pos());
}

void NavPillFrame::sync_pill_immediate() {
    layout_->activate();
    current_rect_ = target_rect_for(active_index_);
    update();
}

void NavPillFrame::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    sync_pill_immediate();
}

void NavPillFrame::showEvent(QShowEvent* event) {
    QFrame::showEvent(event);
    sync_pill_immediate();
}

void NavPillFrame::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    if (!current_rect_.isValid()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(current_dynamic_palette().primary_container);
    p.drawRoundedRect(current_rect_, 16.0, 16.0);
}

TapSeekSlider::TapSeekSlider(Qt::Orientation orientation, QWidget* parent)
    : QSlider(orientation, parent) {}

void TapSeekSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        jump_to_pos(event->position());
    }
    QSlider::mousePressEvent(event);
}

void TapSeekSlider::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) {
        jump_to_pos(event->position());
    }
    QSlider::mouseMoveEvent(event);
}

void TapSeekSlider::jump_to_pos(const QPointF& pos) {
    const int span = maximum() - minimum();
    if (span <= 0) return;
    qreal ratio = 0.0;
    if (orientation() == Qt::Horizontal) {
        ratio = std::clamp(pos.x() / std::max(1.0, static_cast<qreal>(width())), 0.0, 1.0);
    } else {
        ratio = std::clamp(1.0 - (pos.y() / std::max(1.0, static_cast<qreal>(height()))), 0.0, 1.0);
    }
    const int val = minimum() + static_cast<int>(std::llround(ratio * span));
    if (val != value()) setValue(val);
}

MaterialDropdown::MaterialDropdown(QWidget* parent) : QWidget(parent) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    trigger_btn_ = new QPushButton("Select...");
    trigger_btn_->setObjectName("DropdownTrigger");
    trigger_btn_->setCursor(Qt::PointingHandCursor);
    trigger_btn_->setIcon(make_icon(IconKind::ChevronDown, current_dynamic_palette().text_muted, 14));
    lay->addWidget(trigger_btn_);

    connect(trigger_btn_, &QPushButton::clicked, this, &MaterialDropdown::open_popup);
}

void MaterialDropdown::clear() {
    items_.clear();
    current_index_ = -1;
    update_trigger_text();
}

void MaterialDropdown::addItem(const QString& text, const QVariant& data) {
    items_.push_back({text, data});
    if (current_index_ < 0) current_index_ = 0;
    update_trigger_text();
    updateGeometry();
}

void MaterialDropdown::addItems(const QStringList& texts) {
    for (const auto& t : texts) addItem(t);
}

void MaterialDropdown::setCurrentIndex(int index) {
    if (index < -1 || index >= static_cast<int>(items_.size())) return;
    if (current_index_ == index) return;
    current_index_ = index;
    update_trigger_text();
    emit currentIndexChanged(current_index_);
}

QString MaterialDropdown::currentText() const {
    if (current_index_ >= 0 && current_index_ < static_cast<int>(items_.size())) {
        return items_[static_cast<std::size_t>(current_index_)].text;
    }
    return trigger_btn_->text();
}

void MaterialDropdown::setCurrentText(const QString& text) {
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        if (items_[static_cast<std::size_t>(i)].text == text) {
            setCurrentIndex(i);
            return;
        }
    }
}

QVariant MaterialDropdown::currentData() const {
    return itemData(current_index_);
}

QVariant MaterialDropdown::itemData(int index) const {
    if (index < 0 || index >= static_cast<int>(items_.size())) return {};
    return items_[static_cast<std::size_t>(index)].data;
}

void MaterialDropdown::setEditable(bool editable) { editable_ = editable; }
void MaterialDropdown::setSearchPlaceholder(const QString& p) { search_placeholder_ = p; }

QSize MaterialDropdown::sizeHint() const {
    int max_w = fontMetrics().horizontalAdvance(trigger_btn_ ? trigger_btn_->text() : "Select...");
    for (const auto& item : items_) {
        max_w = std::max(max_w, fontMetrics().horizontalAdvance(item.text));
    }
    return QSize(std::clamp(max_w + 52, 114, 290), 34);
}
QSize MaterialDropdown::minimumSizeHint() const { return QSize(96, 32); }

void MaterialDropdown::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
}

void MaterialDropdown::update_trigger_text() {
    if (!trigger_btn_) return;
    if (current_index_ >= 0 && current_index_ < static_cast<int>(items_.size())) {
        trigger_btn_->setText(items_[static_cast<std::size_t>(current_index_)].text);
    } else {
        trigger_btn_->setText("Select...");
    }
    trigger_btn_->setIcon(make_icon(IconKind::ChevronDown, current_dynamic_palette().text_muted, 14));
}

void MaterialDropdown::open_popup() {
    if (items_.empty() && !editable_) return;
    if (!popup_host_) {
        popup_host_ = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint);
        popup_host_->setObjectName("DropdownPopupHost");
        auto* outer = new QVBoxLayout(popup_host_);
        outer->setContentsMargins(0, 0, 0, 0);
        auto* inner = new QFrame(popup_host_);
        inner->setObjectName("DropdownPopupInner");
        auto* v = new QVBoxLayout(inner);
        v->setContentsMargins(8, 8, 8, 8);
        v->setSpacing(6);

        filter_edit_ = new QLineEdit();
        filter_edit_->setPlaceholderText(search_placeholder_);
        filter_edit_->installEventFilter(this);
        v->addWidget(filter_edit_);

        list_widget_ = new QListWidget();
        list_widget_->setMinimumHeight(90);
        list_widget_->setMaximumHeight(240);
        v->addWidget(list_widget_);
        outer->addWidget(inner);

        connect(filter_edit_, &QLineEdit::textChanged, this, &MaterialDropdown::rebuild_popup_list);
        connect(list_widget_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            int idx = item->data(Qt::UserRole).toInt();
            popup_host_->hide();
            setCurrentIndex(idx);
        });
    }

    filter_edit_->clear();
    rebuild_popup_list("");
    QPoint gp = trigger_btn_->mapToGlobal(QPoint(0, trigger_btn_->height() + 4));
    int w = std::max(width(), 210);
    popup_host_->resize(w, std::min(300, static_cast<int>(items_.size()) * 34 + 66));
    popup_host_->move(gp);
    popup_host_->show();
    filter_edit_->setFocus();
}

void MaterialDropdown::rebuild_popup_list(const QString& filter) {
    if (!list_widget_) return;
    list_widget_->clear();
    const QString q = filter.trimmed();
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const auto& e = items_[static_cast<std::size_t>(i)];
        if (!q.isEmpty() && !e.text.contains(q, Qt::CaseInsensitive)) continue;
        auto* item = new QListWidgetItem(e.text, list_widget_);
        item->setData(Qt::UserRole, i);
        if (i == current_index_) list_widget_->setCurrentItem(item);
    }
}

bool MaterialDropdown::eventFilter(QObject* watched, QEvent* event) {
    if (watched == filter_edit_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            if (popup_host_) popup_host_->hide();
            return true;
        }
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && list_widget_ &&
            list_widget_->count() > 0) {
            auto* item = list_widget_->currentItem() ? list_widget_->currentItem() : list_widget_->item(0);
            if (item) {
                int idx = item->data(Qt::UserRole).toInt();
                popup_host_->hide();
                setCurrentIndex(idx);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

FlowLayout::FlowLayout(QWidget* parent, int margin, int hSpacing, int vSpacing)
    : QLayout(parent), h_space_(hSpacing), v_space_(vSpacing) {
    setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::~FlowLayout() {
    while (auto* item = takeAt(0)) delete item;
}

void FlowLayout::addItem(QLayoutItem* item) { items_.append(item); }
int FlowLayout::horizontalSpacing() const {
    return h_space_ >= 0 ? h_space_ : smart_spacing(QStyle::PM_LayoutHorizontalSpacing);
}
int FlowLayout::verticalSpacing() const {
    return v_space_ >= 0 ? v_space_ : smart_spacing(QStyle::PM_LayoutVerticalSpacing);
}
int FlowLayout::count() const { return static_cast<int>(items_.size()); }
QLayoutItem* FlowLayout::itemAt(int index) const { return items_.value(index); }
QLayoutItem* FlowLayout::takeAt(int index) {
    return (index >= 0 && index < items_.size()) ? items_.takeAt(index) : nullptr;
}
Qt::Orientations FlowLayout::expandingDirections() const { return {}; }
bool FlowLayout::hasHeightForWidth() const { return true; }
int FlowLayout::heightForWidth(int width) const { return do_layout(QRect(0, 0, width, 0), true); }
void FlowLayout::setGeometry(const QRect& rect) {
    QLayout::setGeometry(rect);
    do_layout(rect, false);
}
QSize FlowLayout::sizeHint() const { return minimumSize(); }
QSize FlowLayout::minimumSize() const {
    QSize sz;
    for (auto* item : items_) sz = sz.expandedTo(item->minimumSize());
    const auto m = contentsMargins();
    sz += QSize(m.left() + m.right(), m.top() + m.bottom());
    return sz;
}
int FlowLayout::do_layout(const QRect& rect, bool test_only) const {
    int l, t, r, b;
    getContentsMargins(&l, &t, &r, &b);
    QRect eff = rect.adjusted(l, t, -r, -b);
    int x = eff.x();
    int y = eff.y();
    int line_h = 0;

    for (auto* item : items_) {
        const QSize sz = item->sizeHint();
        int next_x = x + sz.width() + horizontalSpacing();
        if (next_x - horizontalSpacing() > eff.right() && line_h > 0) {
            x = eff.x();
            y += line_h + verticalSpacing();
            next_x = x + sz.width() + horizontalSpacing();
            line_h = 0;
        }
        if (!test_only) item->setGeometry(QRect(QPoint(x, y), sz));
        x = next_x;
        line_h = std::max(line_h, sz.height());
    }
    return y + line_h - rect.y() + b;
}
int FlowLayout::smart_spacing(QStyle::PixelMetric pm) const {
    QObject* p = parent();
    if (!p) return 6;
    if (p->isWidgetType()) {
        auto* pw = static_cast<QWidget*>(p);
        return pw->style()->pixelMetric(pm, nullptr, pw);
    }
    return static_cast<QLayout*>(p)->spacing();
}

GamepadDeadzoneWidget::GamepadDeadzoneWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(190, 190);
}

void GamepadDeadzoneWidget::set_deadzone(double inner, double outer) {
    inner_dz_ = std::clamp(inner, 0.0, 0.9);
    outer_dz_ = std::clamp(outer, inner_dz_ + 0.05, 1.0);
    update();
}

void GamepadDeadzoneWidget::set_live_stick(double x, double y) {
    live_x_ = std::clamp(x, -1.0, 1.0);
    live_y_ = std::clamp(y, -1.0, 1.0);
    update();
}

void GamepadDeadzoneWidget::set_label(const QString& title) {
    title_ = title;
    update();
}

void GamepadDeadzoneWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    const QPointF c = rect().center();
    const double r = std::min(width(), height() - 22) * 0.43;

    p.setPen(Qt::NoPen);
    p.setBrush(pal.surface_high);
    p.drawEllipse(c, r, r);

    // Subtle interior crosshair
    p.setPen(QPen(pal.surface_highest, 1.0, Qt::DashLine));
    p.drawLine(QPointF(c.x() - r, c.y()), QPointF(c.x() + r, c.y()));
    p.drawLine(QPointF(c.x(), c.y() - r), QPointF(c.x(), c.y() + r));

    // Outer saturation ring
    p.setPen(QPen(pal.primary, 1.2, Qt::DotLine));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, r * outer_dz_, r * outer_dz_);

    // Inner deadzone disc (borderless tonal fill)
    QColor dz_fill = pal.primary_container;
    dz_fill.setAlpha(180);
    p.setPen(Qt::NoPen);
    p.setBrush(dz_fill);
    p.drawEllipse(c, r * inner_dz_, r * inner_dz_);

    // Live stick vector dot
    p.setBrush(pal.primary);
    p.drawEllipse(QPointF(c.x() + live_x_ * r, c.y() + live_y_ * r), 5.5, 5.5);

    p.setPen(pal.text_muted);
    p.drawText(QRect(0, height() - 20, width(), 18), Qt::AlignCenter, title_);
}

ResponseCurveWidget::ResponseCurveWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(210, 128);
}

void ResponseCurveWidget::set_curve_exponent(double gamma) {
    gamma_ = std::clamp(gamma, 0.25, 3.0);
    update();
}

void ResponseCurveWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    QRectF box = rect().adjusted(12, 10, -12, -16);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.surface_low);
    p.drawRoundedRect(box, 14, 14);

    // Subtle linear baseline diagonal
    p.setPen(QPen(pal.surface_highest, 1.0, Qt::DashLine));
    p.drawLine(box.bottomLeft(), box.topRight());

    QPainterPath path;
    constexpr int kSteps = 32;
    for (int i = 0; i <= kSteps; ++i) {
        double x = static_cast<double>(i) / kSteps;
        double y = std::pow(x, gamma_);
        QPointF pt(box.left() + x * box.width(), box.bottom() - y * box.height());
        if (i == 0) path.moveTo(pt);
        else path.lineTo(pt);
    }
    p.setPen(QPen(pal.primary, 2.4));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

ActuationBarWidget::ActuationBarWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(220, 82);
}

void ActuationBarWidget::set_points(double actuation_mm, double rapid_trigger_mm, double max_mm) {
    actuation_mm_ = std::clamp(actuation_mm, 0.1, max_mm);
    rapid_mm_ = std::clamp(rapid_trigger_mm, 0.05, max_mm);
    max_mm_ = std::max(0.5, max_mm);
    update();
}

void ActuationBarWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& pal = current_dynamic_palette();

    QRectF track(16, 28, width() - 32, 16);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.surface_low);
    p.drawRoundedRect(track, 8, 8);

    const double act_frac = actuation_mm_ / max_mm_;
    QRectF fill(track.left(), track.top(), track.width() * act_frac, track.height());
    p.setPen(Qt::NoPen);
    p.setBrush(pal.primary_container);
    p.drawRoundedRect(fill, 6, 6);

    const double marker_x = fill.right();
    p.setPen(QPen(pal.primary, 2.4));
    p.drawLine(QPointF(marker_x, track.top() - 4), QPointF(marker_x, track.bottom() + 4));

    p.setPen(pal.text);
    p.drawText(QRect(16, 4, width() - 32, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QString("Actuation: %1 mm · Rapid Trigger: %2 mm")
                   .arg(actuation_mm_, 0, 'f', 1)
                   .arg(rapid_mm_, 0, 'f', 2));
}

}  // namespace perry::ui
