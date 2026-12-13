#pragma once

#include <QLayout>
#include <QStyle>
#include <QVector>

namespace phantom_air::gui {

class FlowLayout : public QLayout {
public:
    explicit FlowLayout(QWidget* parent = nullptr, int margin = 0, int h_spacing = 6, int v_spacing = 6);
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

}  // namespace phantom_air::gui
