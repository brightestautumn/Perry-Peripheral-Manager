#pragma once

#include <QPushButton>

#include "phantom_air/models.hpp"
#include "theme.hpp"

namespace phantom_air::gui {

class LightingPreviewCard : public QPushButton {
    Q_OBJECT

public:
    explicit LightingPreviewCard(LightingMode mode,
                                 bool is_custom_sequence = false,
                                 QWidget* parent = nullptr);

    LightingMode mode() const { return mode_; }
    bool is_custom_sequence() const { return is_custom_sequence_; }

    void set_context(const Profile& profile, bool active, MouseFinish finish, bool connected);
    void advance_frame(double elapsed_sec);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    LightingMode mode_;
    bool is_custom_sequence_ = false;
    Profile preview_profile_;
    MouseFinish finish_ = MouseFinish::White;
    bool connected_ = false;
    double elapsed_sec_ = 1.45;
};

}  // namespace phantom_air::gui
