#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QRectF>
#include <QSlider>
#include <QVariant>
#include <QVector>
#include <QWidget>

#include "icons.hpp"

class QBoxLayout;
class QLineEdit;
class QListWidget;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QVariantAnimation;

namespace phantom_air::gui {

// Authentic Material 3 sliding Switch control (track + animated thumb)
class MaterialSwitch : public QAbstractButton {
    Q_OBJECT

public:
    explicit MaterialSwitch(const QString& text = QString(), QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void checkStateSet() override;
    void nextCheckState() override;

private:
    void animate_to(bool checked);

    qreal progress_ = 0.0;
    QVariantAnimation* anim_ = nullptr;
};

// Centered Floating Pill Navigation button (dynamic Material You palette aware)
class NavRailButton : public QAbstractButton {
    Q_OBJECT

public:
    explicit NavRailButton(IconKind icon, const QString& label, QWidget* parent = nullptr);

    void set_compact_bar(bool horizontal);
    void set_paint_active_pill(bool enabled);
    QRectF active_pill_local_rect() const;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    IconKind icon_kind_;
    bool horizontal_ = false;
    bool paint_active_pill_ = true;
};

// Sliding-pill container hosting NavRailButton items in vertical or horizontal orientation
class NavPillFrame : public QFrame {
    Q_OBJECT

public:
    explicit NavPillFrame(QWidget* parent = nullptr);

    QBoxLayout* box_layout() const { return layout_; }
    void set_buttons(const QVector<NavRailButton*>& buttons);
    void set_horizontal(bool horizontal);
    void set_active_index(int index, bool animate = true);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    QRectF target_rect_for(int index) const;
    void sync_pill_immediate();

    QBoxLayout* layout_ = nullptr;
    QVector<NavRailButton*> buttons_;
    bool horizontal_ = false;
    int active_index_ = 0;
    QRectF current_rect_;
    QRectF start_rect_;
    QRectF end_rect_;
    QVariantAnimation* pill_anim_ = nullptr;
};

// Tap-to-seek Slider (clicking anywhere on track immediately moves handle to cursor)
class TapSeekSlider : public QSlider {
    Q_OBJECT

public:
    explicit TapSeekSlider(Qt::Orientation orientation, QWidget* parent = nullptr);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    void jump_to_pos(const QPointF& pos);
};

// Scrollable + Searchable Material 3 Dropdown (clearly elevated above surface cards)
class MaterialDropdown : public QWidget {
    Q_OBJECT

public:
    explicit MaterialDropdown(QWidget* parent = nullptr);

    void clear();
    void addItem(const QString& text, const QVariant& data = QVariant());
    void addItems(const QStringList& texts);
    int count() const { return static_cast<int>(items_.size()); }

    int currentIndex() const { return current_index_; }
    void setCurrentIndex(int index);

    QString currentText() const;
    void setCurrentText(const QString& text);
    QVariant currentData() const;
    QVariant itemData(int index) const;

    void setEditable(bool editable);
    void setSearchPlaceholder(const QString& placeholder);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void currentIndexChanged(int index);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void open_popup();
    void rebuild_popup_list(const QString& filter);
    void update_trigger_text();

    struct ItemEntry {
        QString text;
        QVariant data;
    };

    QVector<ItemEntry> items_;
    int current_index_ = -1;
    QString custom_text_;
    bool editable_ = false;
    QString search_placeholder_ = "Search...";

    QPushButton* trigger_ = nullptr;
    QWidget* popup_ = nullptr;
    QFrame* popup_inner_ = nullptr;
    QLineEdit* search_edit_ = nullptr;
    QListWidget* list_widget_ = nullptr;
    QPushButton* use_custom_btn_ = nullptr;
};

}  // namespace phantom_air::gui
