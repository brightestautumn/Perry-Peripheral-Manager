#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QLayout>
#include <QRectF>
#include <QSlider>
#include <QStyle>
#include <QVariant>
#include <QVector>
#include <QWidget>
#include <vector>

#include "perry_sdk/types.hpp"
#include "perry_ui/icons.hpp"

class QBoxLayout;
class QLineEdit;
class QListWidget;
class QPushButton;
class QVariantAnimation;

namespace perry::ui {

/// Minimal pill toggle switch matching active DynamicPalette.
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

/// Clean Navigation Rail button (compact icon + short label).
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

/// Sliding pill container hosting dynamically visible tabs cleanly.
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

/// Tap-to-seek Slider supporting both Horizontal and Vertical orientations.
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

/// Searchable elevated dropdown menu integrated with DynamicPalette.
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
    std::vector<ItemEntry> items_;
    int current_index_ = -1;
    bool editable_ = false;
    QString search_placeholder_ = "Search...";
    QPushButton* trigger_btn_ = nullptr;
    QFrame* popup_host_ = nullptr;
    QLineEdit* filter_edit_ = nullptr;
    QListWidget* list_widget_ = nullptr;
};

/// Responsive wrapping flow layout.
class FlowLayout : public QLayout {
public:
    explicit FlowLayout(QWidget* parent = nullptr, int margin = 0, int hSpacing = 8, int vSpacing = 8);
    ~FlowLayout() override;

    void addItem(QLayoutItem* item) override;
    int horizontalSpacing() const;
    int verticalSpacing() const;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    int count() const override;
    QLayoutItem* itemAt(int index) const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect& rect) override;
    QSize sizeHint() const override;
    QLayoutItem* takeAt(int index) override;

private:
    int do_layout(const QRect& rect, bool test_only) const;
    int smart_spacing(QStyle::PixelMetric pm) const;
    QVector<QLayoutItem*> items_;
    int h_space_;
    int v_space_;
};

/// Visual interactive Circular Deadzone & Live Stick Telemetry widget (Gamepads).
class GamepadDeadzoneWidget : public QWidget {
    Q_OBJECT
public:
    explicit GamepadDeadzoneWidget(QWidget* parent = nullptr);

    void set_deadzone(double inner, double outer);
    void set_live_stick(double x, double y);
    void set_label(const QString& title);

    QSize sizeHint() const override { return QSize(220, 220); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString title_ = "Stick Calibration";
    double inner_dz_ = 0.08;
    double outer_dz_ = 0.96;
    double live_x_ = 0.0;
    double live_y_ = 0.0;
};

/// Visual Interactive Response Curve graph widget (Gamepads / Sensors).
class ResponseCurveWidget : public QWidget {
    Q_OBJECT
public:
    explicit ResponseCurveWidget(QWidget* parent = nullptr);
    void set_curve_exponent(double gamma);  // 1.0 = linear, <1 fast initial, >1 precision
    QSize sizeHint() const override { return QSize(260, 150); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double gamma_ = 1.0;
};

/// Visual Actuation & Rapid-Trigger Travel Bar (Hall-Effect Keyboards).
class ActuationBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit ActuationBarWidget(QWidget* parent = nullptr);
    void set_points(double actuation_mm, double rapid_trigger_mm, double max_mm = 4.0);
    QSize sizeHint() const override { return QSize(280, 96); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double actuation_mm_ = 1.6;
    double rapid_mm_ = 0.3;
    double max_mm_ = 4.0;
};

}  // namespace perry::ui
