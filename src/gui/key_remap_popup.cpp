#include "key_remap_popup.hpp"

#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>

#include "icons.hpp"
#include "phantom_air/constants.hpp"
#include "phantom_air/input_codes.hpp"
#include "theme.hpp"

namespace phantom_air::gui {

namespace {

QString qt_key_to_token(int key) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return QString(QChar('A' + (key - Qt::Key_A)));
    }
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        return QString(QChar('0' + (key - Qt::Key_0)));
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) {
        return QString("F%1").arg(1 + (key - Qt::Key_F1));
    }
    switch (key) {
        case Qt::Key_Space: return "SPACE";
        case Qt::Key_Return:
        case Qt::Key_Enter: return "ENTER";
        case Qt::Key_Tab: return "TAB";
        case Qt::Key_Escape: return "ESC";
        case Qt::Key_Backspace: return "BACKSPACE";
        case Qt::Key_Delete: return "DELETE";
        case Qt::Key_Insert: return "INSERT";
        case Qt::Key_Home: return "HOME";
        case Qt::Key_End: return "END";
        case Qt::Key_PageUp: return "PAGEUP";
        case Qt::Key_PageDown: return "PAGEDOWN";
        case Qt::Key_Up: return "UP";
        case Qt::Key_Down: return "DOWN";
        case Qt::Key_Left: return "LEFT";
        case Qt::Key_Right: return "RIGHT";
        case Qt::Key_Minus: return "MINUS";
        case Qt::Key_Equal: return "EQUAL";
        case Qt::Key_Comma: return "COMMA";
        case Qt::Key_Period: return "DOT";
        case Qt::Key_Slash: return "SLASH";
        default: return {};
    }
}

}  // namespace

KeyRemapPopup::KeyRemapPopup(QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    setObjectName("KeyRemapPopup");

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);

    auto* card = new QFrame(this);
    card->setObjectName("M3DialogCard");
    card->setMinimumWidth(346);
    card->setMaximumWidth(390);
    auto* shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(30);
    shadow->setOffset(0, 10);
    shadow->setColor(QColor(0, 0, 0, 185));
    card->setGraphicsEffect(shadow);

    auto* cl = new QVBoxLayout(card);
    cl->setContentsMargins(16, 14, 16, 14);
    cl->setSpacing(10);

    auto* head = new QHBoxLayout();
    head->setSpacing(8);
    auto* head_txt = new QVBoxLayout();
    head_txt->setSpacing(2);
    title_lbl_ = new QLabel("Remap Button");
    title_lbl_->setObjectName("SubHeading");
    subtitle_lbl_ = new QLabel();
    subtitle_lbl_->setObjectName("Caption");
    subtitle_lbl_->setWordWrap(true);
    head_txt->addWidget(title_lbl_);
    head_txt->addWidget(subtitle_lbl_);

    reset_btn_ = new QPushButton("Reset");
    reset_btn_->setObjectName("GhostBtn");
    reset_btn_->setIcon(make_icon(IconKind::Reset, QColor("#A8C7FA"), 14));
    auto* close_btn = new QPushButton();
    close_btn->setObjectName("GhostBtn");
    close_btn->setText("×");
    close_btn->setFixedSize(30, 30);

    head->addLayout(head_txt, 1);
    head->addWidget(reset_btn_);
    head->addWidget(close_btn);
    cl->addLayout(head);

    search_edit_ = new QLineEdit();
    search_edit_->setPlaceholderText("Search action, shortcut, or macro...");
    search_edit_->setClearButtonEnabled(true);
    search_edit_->installEventFilter(this);
    cl->addWidget(search_edit_);

    list_widget_ = new QListWidget();
    list_widget_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_widget_->setMinimumHeight(210);
    list_widget_->setMaximumHeight(260);
    list_widget_->setSpacing(2);
    cl->addWidget(list_widget_);

    custom_chord_wrap_ = new QWidget();
    auto* cw_l = new QVBoxLayout(custom_chord_wrap_);
    cw_l->setContentsMargins(0, 4, 0, 0);
    cw_l->setSpacing(6);
    auto* cw_cap = new QLabel("Custom key or shortcut combo");
    cw_cap->setObjectName("Caption");
    cw_l->addWidget(cw_cap);

    auto* cw_row = new QHBoxLayout();
    cw_row->setSpacing(6);
    chord_edit_ = new QLineEdit();
    chord_edit_->setPlaceholderText("e.g. Ctrl+Shift+T or KEY_F13");
    chord_edit_->installEventFilter(this);

    capture_btn_ = new QPushButton("Record");
    capture_btn_->setCheckable(true);
    capture_btn_->setToolTip("Press a key combination to capture");

    apply_chord_btn_ = new QPushButton("Assign");
    apply_chord_btn_->setObjectName("TonalBtn");

    cw_row->addWidget(chord_edit_, 1);
    cw_row->addWidget(capture_btn_);
    cw_row->addWidget(apply_chord_btn_);
    cw_l->addLayout(cw_row);
    cl->addWidget(custom_chord_wrap_);

    outer->addWidget(card);

    connect(close_btn, &QPushButton::clicked, this, &QWidget::hide);
    connect(reset_btn_, &QPushButton::clicked, this, [this]() {
        if (control_index_ < 0) return;
        ButtonBinding chosen = current_control_.default_binding;
        hide();
        emit binding_chosen(control_index_, chosen);
    });
    connect(search_edit_, &QLineEdit::textChanged, this, &KeyRemapPopup::rebuild_list);
    connect(list_widget_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        int opt_idx = item->data(Qt::UserRole).toInt();
        if (opt_idx < 0 || opt_idx >= static_cast<int>(options_.size())) return;
        ButtonBinding chosen = options_[static_cast<std::size_t>(opt_idx)].binding;
        hide();
        emit binding_chosen(control_index_, chosen);
    });
    connect(capture_btn_, &QPushButton::toggled, this, [this](bool checked) {
        capturing_key_ = checked;
        if (checked) {
            capture_btn_->setText("Press keys...");
            chord_edit_->clear();
            chord_edit_->setFocus();
        } else {
            capture_btn_->setText("Record");
        }
    });
    connect(apply_chord_btn_, &QPushButton::clicked, this, &KeyRemapPopup::apply_custom_chord_text);
    connect(chord_edit_, &QLineEdit::returnPressed, this, &KeyRemapPopup::apply_custom_chord_text);
}

void KeyRemapPopup::stop_key_capture() {
    if (capturing_key_) {
        capturing_key_ = false;
        capture_btn_->setChecked(false);
    }
}

bool KeyRemapPopup::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (capturing_key_ && watched == chord_edit_) {
            int key = ke->key();
            if (key == Qt::Key_Control || key == Qt::Key_Shift ||
                key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_Super_L) {
                return true;
            }
            if (key == Qt::Key_Escape && ke->modifiers() == Qt::NoModifier) {
                stop_key_capture();
                return true;
            }
            QString token = qt_key_to_token(key);
            if (!token.isEmpty()) {
                QStringList parts;
                if (ke->modifiers() & Qt::ControlModifier) parts << "CTRL";
                if (ke->modifiers() & Qt::ShiftModifier) parts << "SHIFT";
                if (ke->modifiers() & Qt::AltModifier) parts << "ALT";
                if (ke->modifiers() & Qt::MetaModifier) parts << "SUPER";
                parts << token;
                chord_edit_->setText(parts.join("+"));
                stop_key_capture();
            }
            return true;
        }
        if (ke->key() == Qt::Key_Escape) {
            hide();
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void KeyRemapPopup::apply_custom_chord_text() {
    if (control_index_ < 0 || !current_control_.host_remappable) return;
    std::string raw = chord_edit_->text().trimmed().toStdString();
    if (raw.empty()) return;

    std::string action = raw;
    if (action.rfind("chord:", 0) != 0 && action.rfind("seq:", 0) != 0) {
        action = "chord:" + raw;
    }
    if (!parse_keyboard_action(action).has_value()) {
        subtitle_lbl_->setText("Unknown key or chord — try CTRL+C, F13, or SPACE");
        return;
    }
    ButtonBinding chosen{ActionKind::Keyboard, action, raw};
    hide();
    emit binding_chosen(control_index_, chosen);
}

void KeyRemapPopup::open_for_control(const QRect& anchor_global_rect,
                                     const ControlInputSpec& control,
                                     const ButtonBinding& current_binding,
                                     const std::vector<Macro>& macros) {
    stop_key_capture();
    control_index_ = static_cast<int>(control.index);
    current_control_ = control;
    current_binding_ = current_binding;

    title_lbl_->setText(QString("%1 (%2)")
                            .arg(QString::fromStdString(control.label))
                            .arg(QString::fromStdString(control.short_label)));
    subtitle_lbl_->setText(
        control.host_remappable
            ? QString("Current: %1 · Native & Linux input service actions")
                  .arg(QString::fromStdString(current_binding.label))
            : QString("Current: %1 · Hardware onboard actions only")
                  .arg(QString::fromStdString(current_binding.label)));

    options_.clear();
    auto add_opt = [&](const QString& cat, ActionKind kind, const std::string& action,
                       const std::string& label) {
        bool cur = (current_binding.kind == kind && current_binding.action == action);
        QString blob = (cat + " " + QString::fromStdString(label) + " " +
                        QString::fromStdString(action))
                           .toLower();
        options_.push_back({cat, blob, ButtonBinding{kind, action, label}, cur});
    };

    add_opt("Mouse", ActionKind::Mouse, "left", "Left click");
    add_opt("Mouse", ActionKind::Mouse, "right", "Right click");
    add_opt("Mouse", ActionKind::Mouse, "middle", "Middle click");
    add_opt("Mouse", ActionKind::Mouse, "back", "Back");
    add_opt("Mouse", ActionKind::Mouse, "forward", "Forward");
    add_opt("Mouse", ActionKind::Mouse, "double_click", "Double click");
    add_opt("Mouse", ActionKind::Mouse, "rapid_fire", "Rapid fire");
    add_opt("DPI & Modes", ActionKind::Dpi, "cycle_up", "DPI cycle up");
    add_opt("DPI & Modes", ActionKind::Dpi, "cycle_down", "DPI cycle down");
    if (control.host_remappable) {
        add_opt("DPI & Modes", ActionKind::Dpi, "precision", "Precision hold (0.25x)");
    }
    add_opt("DPI & Modes", ActionKind::Lighting, "next", "Cycle lighting");
    add_opt("DPI & Modes", ActionKind::Profile, "next", "Next profile");
    if (control.index != 0) {
        add_opt("Other", ActionKind::Disabled, "disabled", "Disabled");
    }

    if (control.host_remappable) {
        add_opt("Media", ActionKind::Media, "play_pause", "Play / Pause");
        add_opt("Media", ActionKind::Media, "volume_up", "Volume Up");
        add_opt("Media", ActionKind::Media, "volume_down", "Volume Down");
        add_opt("Media", ActionKind::Media, "mute", "Mute Audio");
        add_opt("Media", ActionKind::Media, "next_song", "Next Track");
        add_opt("Media", ActionKind::Media, "prev_song", "Previous Track");

        add_opt("Shortcuts", ActionKind::Keyboard, "copy", "Copy (Ctrl+C)");
        add_opt("Shortcuts", ActionKind::Keyboard, "paste", "Paste (Ctrl+V)");
        add_opt("Shortcuts", ActionKind::Keyboard, "undo", "Undo (Ctrl+Z)");
        add_opt("Shortcuts", ActionKind::Keyboard, "redo", "Redo (Ctrl+Y)");
        add_opt("Shortcuts", ActionKind::Keyboard, "select_all", "Select All (Ctrl+A)");
        add_opt("Shortcuts", ActionKind::Keyboard, "cut", "Cut (Ctrl+X)");
        add_opt("Shortcuts", ActionKind::Keyboard, "save", "Save (Ctrl+S)");

        for (std::size_t m = 0; m < macros.size(); ++m) {
            add_opt("Macros", ActionKind::Macro, std::to_string(m),
                    "Macro: " + macros[m].name);
        }
    }

    custom_chord_wrap_->setVisible(control.host_remappable);
    chord_edit_->clear();
    if (current_binding.kind == ActionKind::Keyboard) {
        chord_edit_->setText(QString::fromStdString(current_binding.action));
    }

    search_edit_->blockSignals(true);
    search_edit_->clear();
    search_edit_->blockSignals(false);
    rebuild_list("");

    adjustSize();
    QRect screen = QApplication::primaryScreen()
                       ? QApplication::primaryScreen()->availableGeometry()
                       : QRect(0, 0, 1920, 1080);
    if (QWidget* w = parentWidget()) {
        if (w->screen()) screen = w->screen()->availableGeometry();
    }

    // Place next to callout horizontally so the mouse stays unobscured whenever space permits.
    int x = anchor_global_rect.right() + 10;
    if (x + width() > screen.right() - 12) {
        x = anchor_global_rect.left() - width() - 10;
    }
    if (x < screen.left() + 12) {
        x = std::clamp(anchor_global_rect.center().x() - width() / 2,
                       screen.left() + 12, screen.right() - width() - 12);
    }
    int y = std::clamp(anchor_global_rect.top() - 24,
                       screen.top() + 12,
                       std::max(screen.top() + 12, screen.bottom() - height() - 12));
    move(x, y);
    show();
    raise();
    search_edit_->setFocus();
}

void KeyRemapPopup::rebuild_list(const QString& filter) {
    list_widget_->clear();
    const QString needle = filter.trimmed().toLower();
    for (int i = 0; i < static_cast<int>(options_.size()); ++i) {
        const auto& opt = options_[static_cast<std::size_t>(i)];
        if (!needle.isEmpty() && !opt.search_blob.contains(needle)) continue;
        QString label = QString("[%1]  %2")
                            .arg(opt.category, QString::fromStdString(opt.binding.label));
        if (opt.is_current) label += "  ✓";
        auto* item = new QListWidgetItem(label);
        item->setData(Qt::UserRole, i);
        list_widget_->addItem(item);
        if (opt.is_current) {
            list_widget_->setCurrentItem(item);
        }
    }
}

void KeyRemapPopup::hideEvent(QHideEvent* event) {
    stop_key_capture();
    QFrame::hideEvent(event);
    emit closed();
}

}  // namespace phantom_air::gui
