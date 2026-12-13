#pragma once

#include <QFrame>
#include <QRect>
#include <vector>

#include "phantom_air/device_spec.hpp"
#include "phantom_air/models.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace phantom_air::gui {

/// Floating Material Expressive contextual key-remapping popup.
/// Opens beside a tapped control/button on Controls page; tapping outside or pressing
/// Esc closes it and clears selection on the device preview.
class KeyRemapPopup : public QFrame {
    Q_OBJECT

public:
    explicit KeyRemapPopup(QWidget* parent = nullptr);

    void open_for_control(const QRect& anchor_global_rect,
                          const ControlInputSpec& control,
                          const ButtonBinding& current_binding,
                          const std::vector<Macro>& macros);

    int control_index() const { return control_index_; }

signals:
    void binding_chosen(int control_index, const phantom_air::ButtonBinding& binding);
    void closed();

protected:
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct ActionOption {
        QString category;
        QString search_blob;
        ButtonBinding binding;
        bool is_current = false;
    };

    void rebuild_list(const QString& filter);
    void apply_custom_chord_text();
    void stop_key_capture();

    int control_index_ = -1;
    ControlInputSpec current_control_;
    ButtonBinding current_binding_;
    std::vector<ActionOption> options_;

    QLabel* title_lbl_ = nullptr;
    QLabel* subtitle_lbl_ = nullptr;
    QPushButton* reset_btn_ = nullptr;
    QLineEdit* search_edit_ = nullptr;
    QListWidget* list_widget_ = nullptr;

    QWidget* custom_chord_wrap_ = nullptr;
    QLineEdit* chord_edit_ = nullptr;
    QPushButton* capture_btn_ = nullptr;
    QPushButton* apply_chord_btn_ = nullptr;
    bool capturing_key_ = false;
};

}  // namespace phantom_air::gui
