#include "workspace_tabs.hpp"

#include <QAbstractItemView>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <fstream>

#include "perry_ui/theme.hpp"

namespace perry::app {

namespace {

QFrame* make_sheet(const char* name = "M3Sheet") {
    auto* f = new QFrame();
    f->setObjectName(name);
    return f;
}

void clear_layout(QLayout* lay) {
    if (!lay) return;
    while (QLayoutItem* item = lay->takeAt(0)) {
        if (QLayout* sub = item->layout()) clear_layout(sub);
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }
}

std::string qt_key_name(int key) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return "KEY_" + std::string(1, static_cast<char>('A' + (key - Qt::Key_A)));
    }
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        return "KEY_" + std::string(1, static_cast<char>('0' + (key - Qt::Key_0)));
    }
    switch (key) {
        case Qt::Key_Control: return "KEY_LEFTCTRL";
        case Qt::Key_Shift: return "KEY_LEFTSHIFT";
        case Qt::Key_Alt: return "KEY_LEFTALT";
        case Qt::Key_Return:
        case Qt::Key_Enter: return "KEY_ENTER";
        case Qt::Key_Escape: return "KEY_ESC";
        case Qt::Key_Backspace: return "KEY_BACKSPACE";
        case Qt::Key_Tab: return "KEY_TAB";
        case Qt::Key_Space: return "KEY_SPACE";
        default: return "";
    }
}

std::string qt_btn_name(Qt::MouseButton btn) {
    switch (btn) {
        case Qt::LeftButton: return "BTN_LEFT";
        case Qt::RightButton: return "BTN_RIGHT";
        case Qt::MiddleButton: return "BTN_MIDDLE";
        case Qt::BackButton: return "BTN_SIDE";
        case Qt::ForwardButton: return "BTN_EXTRA";
        default: return "";
    }
}

}  // namespace

// ============================================================================
// PerformanceTab — Dynamic Capability-Driven Visual Tuners
// ============================================================================

PerformanceTab::PerformanceTab(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* container = new QWidget();
    sections_layout_ = new QVBoxLayout(container);
    sections_layout_->setContentsMargins(20, 12, 20, 32);
    sections_layout_->setSpacing(16);
    scroll->setWidget(container);

    connect(ctrl_, &AppController::state_changed, this, &PerformanceTab::refresh);
    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) { refresh(); });
    connect(ctrl_, &AppController::telemetry_received, this, &PerformanceTab::on_telemetry);
}

void PerformanceTab::on_telemetry(const perry::sdk::TelemetryFrame& frame) {
    double lx = 0.0, ly = 0.0;
    for (const auto& [k, v] : frame.axes) {
        if (k == "lx") lx = v;
        if (k == "ly") ly = v;
    }
    for (auto* dz : deadzone_widgets_) dz->set_live_stick(lx, ly);

    if (frame.active_dpi_stage && ctrl_->active_state().contains("active_dpi_stage")) {
        int cur = ctrl_->active_state().value("active_dpi_stage", 0);
        if (cur != *frame.active_dpi_stage) {
            ctrl_->active_state()["active_dpi_stage"] = *frame.active_dpi_stage;
            refresh();
        }
    }
}

void PerformanceTab::refresh() {
    clear_layout(sections_layout_);
    deadzone_widgets_.clear();

    auto* inst = ctrl_->active_instance();
    auto* pf = inst ? inst->performance_facet() : nullptr;
    if (!inst || !pf) {
        auto* none = new QLabel("This device exposes no performance tuning parameters.");
        none->setObjectName("Caption");
        sections_layout_->addWidget(none);
        sections_layout_->addStretch(1);
        return;
    }

    const auto sections = pf->performance_sections(ctrl_->active_state());
    for (const auto& sec : sections) {
        auto* sheet = make_sheet("M3Sheet");
        auto* sl = new QVBoxLayout(sheet);
        sl->setContentsMargins(18, 16, 18, 16);
        sl->setSpacing(12);

        auto* t = new QLabel(QString::fromStdString(sec.title));
        t->setObjectName("SectionTitle");
        sl->addWidget(t);
        if (!sec.subtitle.empty()) {
            auto* sub = new QLabel(QString::fromStdString(sec.subtitle));
            sub->setObjectName("Caption");
            sub->setWordWrap(true);
            sl->addWidget(sub);
        }

        for (const auto& item : sec.items) {
            const nlohmann::json* cur_ptr = json_at_path(ctrl_->active_state(), item.key);
            nlohmann::json cur = cur_ptr ? *cur_ptr : nlohmann::json();

            if (item.type == perry::sdk::PerfControlType::DpiStages) {
                int active_stage = ctrl_->active_state().value("active_dpi_stage", 0);
                if (!cur.is_array()) continue;
                for (int i = 0; i < static_cast<int>(cur.size()); ++i) {
                    const auto& st = cur[static_cast<std::size_t>(i)];
                    auto* row_box = make_sheet("M3SubSheet");
                    auto* rbl = new QHBoxLayout(row_box);
                    rbl->setContentsMargins(12, 8, 12, 8);
                    rbl->setSpacing(10);

                    auto* act_btn = new QPushButton(QString("Stage %1").arg(i + 1));
                    act_btn->setObjectName("PillBtn");
                    act_btn->setCheckable(true);
                    act_btn->setChecked(i == active_stage);

                    auto* en_sw = new perry::ui::MaterialSwitch();
                    en_sw->setChecked(st.value("enabled", true));

                    int dpi_val = st.value("value", 800);
                    auto* val_lbl = new QLabel(QString("%1 DPI").arg(dpi_val));
                    val_lbl->setFixedWidth(74);

                    auto* slider = new perry::ui::TapSeekSlider(Qt::Horizontal);
                    const auto& steps = item.discrete_steps;
                    if (!steps.empty()) {
                        slider->setRange(0, static_cast<int>(steps.size()) - 1);
                        int closest_idx = 0;
                        double best_d = 1e9;
                        for (int si = 0; si < static_cast<int>(steps.size()); ++si) {
                            double d = std::abs(steps[static_cast<std::size_t>(si)] - dpi_val);
                            if (d < best_d) {
                                best_d = d;
                                closest_idx = si;
                            }
                        }
                        slider->setValue(closest_idx);
                    } else {
                        slider->setRange(static_cast<int>(item.min_val), static_cast<int>(item.max_val));
                        slider->setValue(dpi_val);
                    }

                    std::string col_hex = st.value("color", "#0077FF");
                    auto* col_btn = new QPushButton();
                    col_btn->setFixedSize(26, 26);
                    col_btn->setStyleSheet(QString("background-color: %1; border-radius: 8px; border: none;")
                                               .arg(QString::fromStdString(col_hex)));

                    rbl->addWidget(act_btn);
                    rbl->addWidget(en_sw);
                    rbl->addWidget(slider, 1);
                    rbl->addWidget(val_lbl);
                    rbl->addWidget(col_btn);
                    sl->addWidget(row_box);

                    connect(act_btn, &QPushButton::clicked, this, [this, i]() {
                        ctrl_->active_state()["active_dpi_stage"] = i;
                        ctrl_->mark_state_edited(false);
                    });
                    connect(en_sw, &QAbstractButton::toggled, this, [this, key = item.key, i](bool on) {
                        auto* ptr = json_at_path(ctrl_->active_state(), key);
                        if (!ptr) return;
                        nlohmann::json arr = *ptr;
                        arr[static_cast<std::size_t>(i)]["enabled"] = on;
                        set_json_at_path(ctrl_->active_state(), key, arr);
                        ctrl_->mark_state_edited(false);
                    });
                    connect(slider, &QSlider::valueChanged, this,
                            [this, key = item.key, i, steps, val_lbl](int sv) {
                                int actual = steps.empty()
                                                 ? sv
                                                 : static_cast<int>(steps[static_cast<std::size_t>(sv)]);
                                val_lbl->setText(QString("%1 DPI").arg(actual));
                                auto* ptr = json_at_path(ctrl_->active_state(), key);
                                if (!ptr) return;
                                nlohmann::json arr = *ptr;
                                arr[static_cast<std::size_t>(i)]["value"] = actual;
                                set_json_at_path(ctrl_->active_state(), key, arr);
                                ctrl_->mark_state_edited(false);
                            });
                    connect(col_btn, &QPushButton::clicked, this,
                            [this, key = item.key, i, col_hex]() {
                                QDialog dlg(this);
                                dlg.setWindowTitle(QString("Stage %1 Indicator Color").arg(i + 1));
                                dlg.resize(440, 320);
                                auto* dv = new QVBoxLayout(&dlg);
                                dv->setContentsMargins(18, 16, 18, 16);
                                dv->setSpacing(12);
                                auto* card = make_sheet("M3DialogCard");
                                auto* cv = new QVBoxLayout(card);
                                cv->setContentsMargins(16, 14, 16, 14);
                                cv->setSpacing(12);

                                auto* wheel = new perry::ui::PerryColorWheelPanel(card);
                                perry::sdk::LightingColorRange cr;
                                if (auto* lf = ctrl_->active_instance()
                                                   ? ctrl_->active_instance()->lighting_facet()
                                                   : nullptr) {
                                    cr = lf->lighting_descriptor().color_range;
                                }
                                wheel->set_descriptor(cr, 0, 7, 0, 5, false);
                                wheel->set_show_presets(false);
                                QColor selected_col(QString::fromStdString(col_hex));
                                wheel->set_state(selected_col, 7, 0);
                                connect(wheel, &perry::ui::PerryColorWheelPanel::color_changed,
                                        &dlg, [&](const QColor& c) { selected_col = c; });
                                cv->addWidget(wheel);

                                auto* brow = new QHBoxLayout();
                                auto* cancel_b = new QPushButton("Cancel");
                                cancel_b->setObjectName("GhostBtn");
                                auto* ok_b = new QPushButton("Set Stage Color");
                                ok_b->setObjectName("PrimaryBtn");
                                brow->addStretch(1);
                                brow->addWidget(cancel_b);
                                brow->addWidget(ok_b);
                                cv->addLayout(brow);
                                dv->addWidget(card);

                                connect(cancel_b, &QPushButton::clicked, &dlg, &QDialog::reject);
                                connect(ok_b, &QPushButton::clicked, &dlg, &QDialog::accept);
                                if (dlg.exec() != QDialog::Accepted || !selected_col.isValid()) return;

                                auto* ptr = json_at_path(ctrl_->active_state(), key);
                                if (!ptr) return;
                                nlohmann::json arr = *ptr;
                                arr[static_cast<std::size_t>(i)]["color"] =
                                    selected_col.name(QColor::HexRgb).toStdString();
                                set_json_at_path(ctrl_->active_state(), key, arr);
                                ctrl_->mark_state_edited(false);
                            });
                }
            } else if (item.type == perry::sdk::PerfControlType::GamepadDeadzone) {
                double inner = cur.is_number() ? cur.get<double>() : 0.08;
                auto* row = new QHBoxLayout();
                auto* viz = new perry::ui::GamepadDeadzoneWidget();
                viz->set_label(QString::fromStdString(item.label));
                viz->set_deadzone(inner, 0.96);
                deadzone_widgets_.push_back(viz);

                auto* ctrl_col = new QVBoxLayout();
                auto* lbl = new QLabel(QString("%1: %2%").arg(QString::fromStdString(item.label))
                                           .arg(static_cast<int>(std::llround(inner * 100.0))));
                auto* sl_dz = new perry::ui::TapSeekSlider(Qt::Horizontal);
                sl_dz->setRange(0, 45);
                sl_dz->setValue(static_cast<int>(std::llround(inner * 100.0)));
                ctrl_col->addWidget(lbl);
                ctrl_col->addWidget(sl_dz);
                ctrl_col->addStretch(1);

                row->addWidget(viz);
                row->addLayout(ctrl_col, 1);
                sl->addLayout(row);
                connect(sl_dz, &QSlider::valueChanged, this, [this, key = item.key, viz, lbl, name = item.label](int pct) {
                    double v = pct / 100.0;
                    viz->set_deadzone(v, 0.96);
                    lbl->setText(QString("%1: %2%").arg(QString::fromStdString(name)).arg(pct));
                    set_json_at_path(ctrl_->active_state(), key, v);
                    ctrl_->mark_state_edited(false);
                });
            } else if (item.type == perry::sdk::PerfControlType::ResponseCurve) {
                double gamma = cur.is_number() ? cur.get<double>() : 1.0;
                auto* row = new QHBoxLayout();
                auto* curve = new perry::ui::ResponseCurveWidget();
                curve->set_curve_exponent(gamma);
                auto* col = new QVBoxLayout();
                auto* lbl = new QLabel(QString("%1: %2").arg(QString::fromStdString(item.label))
                                           .arg(gamma, 0, 'f', 2));
                auto* sl_g = new perry::ui::TapSeekSlider(Qt::Horizontal);
                sl_g->setRange(40, 250);
                sl_g->setValue(static_cast<int>(std::llround(gamma * 100.0)));
                col->addWidget(lbl);
                col->addWidget(sl_g);
                col->addStretch(1);
                row->addWidget(curve);
                row->addLayout(col, 1);
                sl->addLayout(row);
                connect(sl_g, &QSlider::valueChanged, this, [this, key = item.key, curve, lbl, name = item.label](int v) {
                    double g = v / 100.0;
                    curve->set_curve_exponent(g);
                    lbl->setText(QString("%1: %2").arg(QString::fromStdString(name)).arg(g, 0, 'f', 2));
                    set_json_at_path(ctrl_->active_state(), key, g);
                    ctrl_->mark_state_edited(false);
                });
            } else if (item.type == perry::sdk::PerfControlType::ActuationRange) {
                double act = cur.is_number() ? cur.get<double>() : 1.6;
                auto* bar = new perry::ui::ActuationBarWidget();
                bar->set_points(act, 0.3, item.max_val > 0 ? item.max_val : 4.0);
                auto* sl_act = new perry::ui::TapSeekSlider(Qt::Horizontal);
                sl_act->setRange(1, static_cast<int>(std::llround((item.max_val > 0 ? item.max_val : 4.0) * 10.0)));
                sl_act->setValue(static_cast<int>(std::llround(act * 10.0)));
                sl->addWidget(bar);
                sl->addWidget(sl_act);
                connect(sl_act, &QSlider::valueChanged, this, [this, key = item.key, bar, max_v = item.max_val](int tenths) {
                    double mm = tenths / 10.0;
                    bar->set_points(mm, 0.3, max_v > 0 ? max_v : 4.0);
                    set_json_at_path(ctrl_->active_state(), key, mm);
                    ctrl_->mark_state_edited(false);
                });
            } else if (item.type == perry::sdk::PerfControlType::Segmented) {
                auto* row = new QHBoxLayout();
                row->addWidget(new QLabel(QString::fromStdString(item.label)));
                std::string cur_s = cur.is_string() ? cur.get<std::string>()
                                                    : (cur.is_number_integer() ? std::to_string(cur.get<int>()) : "");
                for (const auto& [cid, clabel] : item.choices) {
                    auto* b = new QPushButton(QString::fromStdString(clabel));
                    b->setObjectName("PillBtn");
                    b->setCheckable(true);
                    b->setChecked(cid == cur_s);
                    row->addWidget(b);
                    connect(b, &QPushButton::clicked, this, [this, key = item.key, cid, was_num = cur.is_number_integer()]() {
                        if (was_num) {
                            set_json_at_path(ctrl_->active_state(), key, std::atoi(cid.c_str()));
                        } else {
                            set_json_at_path(ctrl_->active_state(), key, cid);
                        }
                        ctrl_->mark_state_edited(false);
                    });
                }
                row->addStretch(1);
                sl->addLayout(row);
            } else if (item.type == perry::sdk::PerfControlType::Toggle) {
                auto* sw = new perry::ui::MaterialSwitch(QString::fromStdString(item.label));
                sw->setChecked(cur.is_boolean() ? cur.get<bool>() : false);
                sl->addWidget(sw);
                connect(sw, &QAbstractButton::toggled, this, [this, key = item.key](bool on) {
                    set_json_at_path(ctrl_->active_state(), key, on);
                    ctrl_->mark_state_edited(false);
                });
            } else {
                // Slider / IntSpin
                double val = cur.is_number() ? cur.get<double>() : item.min_val;
                auto* row = new QHBoxLayout();
                auto* lbl = new QLabel(QString::fromStdString(item.label));
                auto* sl_num = new perry::ui::TapSeekSlider(Qt::Horizontal);
                sl_num->setRange(static_cast<int>(item.min_val), static_cast<int>(item.max_val));
                sl_num->setValue(static_cast<int>(std::llround(val)));
                auto* val_lbl = new QLabel(QString("%1 %2").arg(static_cast<int>(std::llround(val)))
                                               .arg(QString::fromStdString(item.unit)));
                val_lbl->setFixedWidth(70);
                row->addWidget(lbl);
                row->addWidget(sl_num, 1);
                row->addWidget(val_lbl);
                sl->addLayout(row);
                connect(sl_num, &QSlider::valueChanged, this, [this, key = item.key, unit = item.unit, val_lbl](int v) {
                    val_lbl->setText(QString("%1 %2").arg(v).arg(QString::fromStdString(unit)));
                    set_json_at_path(ctrl_->active_state(), key, v);
                    ctrl_->mark_state_edited(false);
                });
            }
        }

        sections_layout_->addWidget(sheet);
    }
    sections_layout_->addStretch(1);
}

// ============================================================================
// MacrosTab — Device-Agnostic Macro Studio & Execution Backend
// ============================================================================

MacrosTab::MacrosTab(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* container = new QWidget();
    auto* grid = new QGridLayout(container);
    grid->setContentsMargins(20, 12, 20, 28);
    grid->setSpacing(16);

    // Left: Macro Library
    auto* left_sheet = make_sheet("M3Sheet");
    left_sheet->setMinimumWidth(260);
    left_sheet->setMaximumWidth(320);
    auto* ll = new QVBoxLayout(left_sheet);
    ll->setContentsMargins(16, 16, 16, 16);
    ll->setSpacing(10);

    auto* lt = new QLabel("Macros");
    lt->setObjectName("SectionTitle");
    ll->addWidget(lt);

    auto* lh_btns = new QHBoxLayout();
    lh_btns->setSpacing(6);
    auto* add_btn = new QPushButton("+ New");
    add_btn->setObjectName("TonalBtn");
    auto* dup_btn = new QPushButton("Dup");
    dup_btn->setObjectName("GhostBtn");
    auto* del_btn = new QPushButton("Del");
    del_btn->setObjectName("DangerBtn");
    lh_btns->addWidget(add_btn, 1);
    lh_btns->addWidget(dup_btn);
    lh_btns->addWidget(del_btn);
    ll->addLayout(lh_btns);

    macro_list_ = new QListWidget();
    ll->addWidget(macro_list_, 1);

    auto* io_row = new QHBoxLayout();
    auto* imp_btn = new QPushButton("Import JSON");
    imp_btn->setObjectName("GhostBtn");
    auto* exp_btn = new QPushButton("Export JSON");
    exp_btn->setObjectName("GhostBtn");
    io_row->addWidget(imp_btn);
    io_row->addWidget(exp_btn);
    ll->addLayout(io_row);

    // Right: Macro Editor
    auto* right_sheet = make_sheet("M3Sheet");
    auto* rl = new QVBoxLayout(right_sheet);
    rl->setContentsMargins(18, 16, 18, 16);
    rl->setSpacing(12);

    auto* meta_row = new perry::ui::FlowLayout(nullptr, 0, 8, 8);
    auto* meta_wrap = new QWidget();
    meta_wrap->setLayout(meta_row);
    name_edit_ = new QLineEdit();
    name_edit_->setPlaceholderText("Macro name");
    repeat_dd_ = new perry::ui::MaterialDropdown();
    repeat_dd_->addItem("Once", "once");
    repeat_dd_->addItem("Repeat N times", "count");
    repeat_dd_->addItem("While held", "while_pressed");
    repeat_dd_->addItem("Toggle", "toggle");
    repeat_spin_ = new QSpinBox();
    repeat_spin_->setRange(1, 255);
    backend_dd_ = new perry::ui::MaterialDropdown();
    backend_dd_->addItem("Host Daemon (perry-inputd)", "host");
    backend_dd_->addItem("Onboard Firmware", "onboard");
    record_btn_ = new QPushButton("Record Input");
    record_btn_->setCheckable(true);
    meta_row->addWidget(name_edit_);
    meta_row->addWidget(repeat_dd_);
    meta_row->addWidget(repeat_spin_);
    meta_row->addWidget(backend_dd_);
    meta_row->addWidget(record_btn_);
    rl->addWidget(meta_wrap);

    auto* ev_row = new perry::ui::FlowLayout(nullptr, 0, 8, 8);
    auto* ev_wrap = new QWidget();
    ev_wrap->setLayout(ev_row);
    ev_kind_dd_ = new perry::ui::MaterialDropdown();
    ev_kind_dd_->addItem("Key Down", "key_down");
    ev_kind_dd_->addItem("Key Up", "key_up");
    ev_kind_dd_->addItem("Mouse Down", "mouse_down");
    ev_kind_dd_->addItem("Mouse Up", "mouse_up");
    ev_kind_dd_->addItem("Wheel", "wheel");
    ev_val_dd_ = new perry::ui::MaterialDropdown();
    ev_val_dd_->addItems({"KEY_A", "KEY_C", "KEY_V", "KEY_SPACE", "KEY_ENTER", "BTN_LEFT", "BTN_RIGHT"});
    ev_delay_spin_ = new QSpinBox();
    ev_delay_spin_->setRange(0, 60000);
    ev_delay_spin_->setValue(20);
    ev_delay_spin_->setSuffix(" ms");
    auto* add_ev_btn = new QPushButton("+ Add Step");
    add_ev_btn->setObjectName("TonalBtn");
    ev_row->addWidget(ev_kind_dd_);
    ev_row->addWidget(ev_val_dd_);
    ev_row->addWidget(ev_delay_spin_);
    ev_row->addWidget(add_ev_btn);
    rl->addWidget(ev_wrap);

    events_table_ = new QTableWidget(0, 4);
    events_table_->setHorizontalHeaderLabels({"#", "Kind", "Value", "Delay (ms)"});
    events_table_->verticalHeader()->setVisible(false);
    events_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    events_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    rl->addWidget(events_table_, 1);

    auto* step_row = new perry::ui::FlowLayout(nullptr, 0, 8, 8);
    auto* step_wrap = new QWidget();
    step_wrap->setLayout(step_row);
    auto* up_btn = new QPushButton("Up");
    auto* dn_btn = new QPushButton("Down");
    auto* rm_btn = new QPushButton("Remove Step");
    step_row->addWidget(up_btn);
    step_row->addWidget(dn_btn);
    step_row->addWidget(rm_btn);

    assign_input_dd_ = new perry::ui::MaterialDropdown();
    auto* assign_btn = new QPushButton("Assign to Control");
    assign_btn->setObjectName("TonalBtn");
    step_row->addWidget(assign_input_dd_);
    step_row->addWidget(assign_btn);
    rl->addWidget(step_wrap);

    grid->addWidget(left_sheet, 0, 0);
    grid->addWidget(right_sheet, 0, 1);
    grid->setColumnStretch(0, 0);
    grid->setColumnStretch(1, 1);
    scroll->setWidget(container);

    connect(macro_list_, &QListWidget::currentRowChanged, this, [this](int r) {
        if (syncing_) return;
        selected_macro_ = r;
        refresh_events_table();
    });
    connect(add_btn, &QPushButton::clicked, this, [this]() {
        auto list = ctrl_->macros();
        perry::sdk::MacroDef m;
        m.id = "macro-" + std::to_string(list.size() + 1);
        m.name = "Macro " + std::to_string(list.size() + 1);
        list.push_back(std::move(m));
        selected_macro_ = static_cast<int>(list.size()) - 1;
        ctrl_->save_macros_and_sync(list);
        refresh();
    });
    connect(dup_btn, &QPushButton::clicked, this, [this]() {
        auto list = ctrl_->macros();
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(list.size())) return;
        auto cp = list[static_cast<std::size_t>(selected_macro_)];
        cp.id += "-copy";
        cp.name += " Copy";
        list.push_back(std::move(cp));
        selected_macro_ = static_cast<int>(list.size()) - 1;
        ctrl_->save_macros_and_sync(list);
        refresh();
    });
    connect(del_btn, &QPushButton::clicked, this, [this]() {
        auto list = ctrl_->macros();
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(list.size())) return;
        list.erase(list.begin() + selected_macro_);
        selected_macro_ = list.empty() ? -1 : 0;
        ctrl_->save_macros_and_sync(list);
        refresh();
    });
    connect(name_edit_, &QLineEdit::textEdited, this, [this](const QString& txt) {
        if (syncing_ || selected_macro_ < 0) return;
        auto list = ctrl_->macros();
        if (selected_macro_ >= static_cast<int>(list.size())) return;
        std::string s = txt.trimmed().toStdString();
        if (!s.empty()) {
            list[static_cast<std::size_t>(selected_macro_)].name = s;
            ctrl_->save_macros_and_sync(list);
        }
    });
    connect(repeat_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [this](int) {
        if (syncing_ || selected_macro_ < 0) return;
        auto list = ctrl_->macros();
        if (selected_macro_ >= static_cast<int>(list.size())) return;
        list[static_cast<std::size_t>(selected_macro_)].repeat =
            repeat_dd_->currentData().toString().toStdString();
        ctrl_->save_macros_and_sync(list);
    });
    connect(repeat_spin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (syncing_ || selected_macro_ < 0) return;
        auto list = ctrl_->macros();
        if (selected_macro_ >= static_cast<int>(list.size())) return;
        list[static_cast<std::size_t>(selected_macro_)].repeat_count = v;
        ctrl_->save_macros_and_sync(list);
    });
    connect(backend_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [this](int) {
        if (syncing_ || selected_macro_ < 0) return;
        auto list = ctrl_->macros();
        if (selected_macro_ >= static_cast<int>(list.size())) return;
        list[static_cast<std::size_t>(selected_macro_)].backend =
            backend_dd_->currentData().toString() == "onboard"
                ? perry::sdk::MacroBackend::OnboardFirmware
                : perry::sdk::MacroBackend::HostDaemon;
        ctrl_->save_macros_and_sync(list);
    });
    connect(add_ev_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0) return;
        auto list = ctrl_->macros();
        if (selected_macro_ >= static_cast<int>(list.size())) return;
        perry::sdk::MacroEvent ev;
        ev.kind = ev_kind_dd_->currentData().toString().toStdString();
        ev.value = ev_val_dd_->currentText().toStdString();
        ev.delay_ms = ev_delay_spin_->value();
        list[static_cast<std::size_t>(selected_macro_)].events.push_back(std::move(ev));
        ctrl_->save_macros_and_sync(list);
        refresh_events_table();
    });
    connect(up_btn, &QPushButton::clicked, this, [this]() {
        int r = events_table_->currentRow();
        auto list = ctrl_->macros();
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(list.size())) return;
        auto& evs = list[static_cast<std::size_t>(selected_macro_)].events;
        if (r > 0 && r < static_cast<int>(evs.size())) {
            std::swap(evs[static_cast<std::size_t>(r)], evs[static_cast<std::size_t>(r - 1)]);
            ctrl_->save_macros_and_sync(list);
            refresh_events_table();
        }
    });
    connect(dn_btn, &QPushButton::clicked, this, [this]() {
        int r = events_table_->currentRow();
        auto list = ctrl_->macros();
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(list.size())) return;
        auto& evs = list[static_cast<std::size_t>(selected_macro_)].events;
        if (r >= 0 && r + 1 < static_cast<int>(evs.size())) {
            std::swap(evs[static_cast<std::size_t>(r)], evs[static_cast<std::size_t>(r + 1)]);
            ctrl_->save_macros_and_sync(list);
            refresh_events_table();
        }
    });
    connect(rm_btn, &QPushButton::clicked, this, [this]() {
        int r = events_table_->currentRow();
        auto list = ctrl_->macros();
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(list.size())) return;
        auto& evs = list[static_cast<std::size_t>(selected_macro_)].events;
        if (r >= 0 && r < static_cast<int>(evs.size())) {
            evs.erase(evs.begin() + r);
            ctrl_->save_macros_and_sync(list);
            refresh_events_table();
        }
    });
    connect(record_btn_, &QPushButton::toggled, this, &MacrosTab::toggle_record);

    connect(assign_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || !ctrl_->active_instance()) return;
        auto* cf = ctrl_->active_instance()->controls_facet();
        if (!cf) return;
        std::string cid = assign_input_dd_->currentData().toString().toStdString();
        if (cid.empty()) return;
        const auto& mac = ctrl_->macros()[static_cast<std::size_t>(selected_macro_)];
        perry::sdk::ControlBindingState b{cid, "macro", std::to_string(selected_macro_), mac.name};
        cf->write_binding(ctrl_->active_state(), cid, b);
        ctrl_->mark_state_edited(false);
        emit ctrl_->status_toast("Assigned macro '" + QString::fromStdString(mac.name) + "'", false);
    });

    connect(exp_btn, &QPushButton::clicked, this, [this]() {
        if (selected_macro_ < 0 || selected_macro_ >= static_cast<int>(ctrl_->macros().size())) return;
        QString p = QFileDialog::getSaveFileName(this, "Export Macro", "macro.json", "JSON (*.json)");
        if (p.isEmpty()) return;
        std::ofstream out(p.toStdString(), std::ios::trunc);
        out << perry::sdk::to_json(ctrl_->macros()[static_cast<std::size_t>(selected_macro_)]).dump(2) << '\n';
    });
    connect(imp_btn, &QPushButton::clicked, this, [this]() {
        QString p = QFileDialog::getOpenFileName(this, "Import Macro", "", "JSON (*.json)");
        if (p.isEmpty()) return;
        try {
            std::ifstream in(p.toStdString());
            nlohmann::json j;
            in >> j;
            auto m = perry::sdk::macro_def_from_json(j);
            auto list = ctrl_->macros();
            list.push_back(std::move(m));
            ctrl_->save_macros_and_sync(list);
            refresh();
        } catch (const std::exception& ex) {
            emit ctrl_->status_toast(QString::fromStdString(ex.what()), true);
        }
    });

    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) { refresh(); });
}

void MacrosTab::toggle_record(bool checked) {
    if (checked && selected_macro_ < 0) {
        record_btn_->setChecked(false);
        emit ctrl_->status_toast("Select or create a macro first", true);
        return;
    }
    recording_ = checked;
    record_btn_->setText(checked ? "Stop Recording" : "Record Input");
    if (checked) record_timer_.restart();
}

bool MacrosTab::handle_global_event(QObject* obj, QEvent* event) {
    if (!recording_ || selected_macro_ < 0 || !obj->isWidgetType()) return false;
    if (obj == record_btn_) return false;
    std::string kind, val;
    if (event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (!ke->isAutoRepeat()) {
            kind = "key_down";
            val = qt_key_name(ke->key());
        }
    } else if (event->type() == QEvent::KeyRelease) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (!ke->isAutoRepeat()) {
            kind = "key_up";
            val = qt_key_name(ke->key());
        }
    } else if (event->type() == QEvent::MouseButtonPress) {
        kind = "mouse_down";
        val = qt_btn_name(static_cast<QMouseEvent*>(event)->button());
    } else if (event->type() == QEvent::MouseButtonRelease) {
        kind = "mouse_up";
        val = qt_btn_name(static_cast<QMouseEvent*>(event)->button());
    }
    if (kind.empty() || val.empty()) return false;

    int elapsed = std::clamp(static_cast<int>(record_timer_.restart()), 0, 60000);
    auto list = ctrl_->macros();
    if (selected_macro_ >= static_cast<int>(list.size())) return false;
    auto& evs = list[static_cast<std::size_t>(selected_macro_)].events;
    if (!evs.empty()) evs.back().delay_ms = elapsed;
    evs.push_back({kind, val, 20});
    ctrl_->save_macros_and_sync(list);
    refresh_events_table();
    return true;
}

void MacrosTab::refresh() {
    syncing_ = true;
    macro_list_->clear();
    const auto& list = ctrl_->macros();
    for (const auto& m : list) {
        macro_list_->addItem(QString("%1 (%2)").arg(QString::fromStdString(m.name)).arg(m.events.size()));
    }
    if (selected_macro_ >= static_cast<int>(list.size())) {
        selected_macro_ = list.empty() ? -1 : 0;
    }
    if (selected_macro_ >= 0) macro_list_->setCurrentRow(selected_macro_);

    assign_input_dd_->clear();
    if (auto* inst = ctrl_->active_instance()) {
        if (auto* cf = inst->controls_facet()) {
            auto cd = cf->controls_descriptor();
            if (cd.remap_allowed) {
                for (const auto& inp : cd.inputs) {
                    if (inp.programmable && inp.supports_macros) {
                        assign_input_dd_->addItem(QString::fromStdString(inp.label),
                                                  QString::fromStdString(inp.id));
                    }
                }
            }
        }
    }
    syncing_ = false;
    refresh_events_table();
}

void MacrosTab::refresh_events_table() {
    syncing_ = true;
    events_table_->setRowCount(0);
    const auto& list = ctrl_->macros();
    if (selected_macro_ >= 0 && selected_macro_ < static_cast<int>(list.size())) {
        const auto& m = list[static_cast<std::size_t>(selected_macro_)];
        name_edit_->setText(QString::fromStdString(m.name));
        repeat_spin_->setValue(m.repeat_count);
        for (int i = 0; i < repeat_dd_->count(); ++i) {
            if (repeat_dd_->itemData(i).toString().toStdString() == m.repeat) {
                repeat_dd_->setCurrentIndex(i);
                break;
            }
        }
        backend_dd_->setCurrentIndex(m.backend == perry::sdk::MacroBackend::OnboardFirmware ? 1 : 0);
        events_table_->setRowCount(static_cast<int>(m.events.size()));
        for (int r = 0; r < static_cast<int>(m.events.size()); ++r) {
            const auto& e = m.events[static_cast<std::size_t>(r)];
            events_table_->setItem(r, 0, new QTableWidgetItem(QString::number(r + 1)));
            events_table_->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(e.kind)));
            events_table_->setItem(r, 2, new QTableWidgetItem(QString::fromStdString(e.value)));
            events_table_->setItem(r, 3, new QTableWidgetItem(QString::number(e.delay_ms)));
        }
    }
    syncing_ = false;
}

// ============================================================================
// DeviceTab — Always-Available Hardware Info, Connectivity, Onboard & Maintenance
// ============================================================================

DeviceTab::DeviceTab(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* page = new QWidget();
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(20, 12, 20, 32);
    root->setSpacing(14);

    // 1. Hardware Information
    auto* hw_sheet = make_sheet("M3Sheet");
    auto* hwl = new QVBoxLayout(hw_sheet);
    hwl->setContentsMargins(18, 16, 18, 16);
    auto* hw_title = new QLabel("Hardware Information");
    hw_title->setObjectName("SectionTitle");
    hwl->addWidget(hw_title);
    auto* hw_form = new QFormLayout();
    hw_name_lbl_ = new QLabel();
    hw_vendor_lbl_ = new QLabel();
    hw_ids_lbl_ = new QLabel();
    hw_fw_lbl_ = new QLabel();
    hw_bus_lbl_ = new QLabel();
    hw_form->addRow("Device Name:", hw_name_lbl_);
    hw_form->addRow("Manufacturer / Model:", hw_vendor_lbl_);
    hw_form->addRow("Hardware Identifiers:", hw_ids_lbl_);
    hw_form->addRow("Firmware Version:", hw_fw_lbl_);
    hw_form->addRow("Connection Type:", hw_bus_lbl_);
    hwl->addLayout(hw_form);
    root->addWidget(hw_sheet);

    // 2. Connectivity
    auto* cn_sheet = make_sheet("M3Sheet");
    auto* cnl = new QVBoxLayout(cn_sheet);
    cnl->setContentsMargins(18, 16, 18, 16);
    auto* cn_title = new QLabel("Connectivity & Diagnostics");
    cn_title->setObjectName("SectionTitle");
    cnl->addWidget(cn_title);
    conn_form_ = new QFormLayout();
    conn_status_lbl_ = new QLabel();
    conn_transport_lbl_ = new QLabel();
    conn_battery_lbl_ = new QLabel();
    conn_battery_row_ = new QWidget();
    auto* brl = new QHBoxLayout(conn_battery_row_);
    brl->setContentsMargins(0, 0, 0, 0);
    brl->addWidget(conn_battery_lbl_);
    diag_summary_lbl_ = new QLabel("Ready");
    diag_summary_lbl_->setWordWrap(true);
    conn_form_->addRow("Status:", conn_status_lbl_);
    conn_form_->addRow("Transport Path:", conn_transport_lbl_);
    conn_form_->addRow("Battery:", conn_battery_row_);
    conn_form_->addRow("Sync / State:", diag_summary_lbl_);
    cnl->addLayout(conn_form_);
    root->addWidget(cn_sheet);

    // 3. Onboard Features
    auto* ob_sheet = make_sheet("M3Sheet");
    auto* obl = new QVBoxLayout(ob_sheet);
    obl->setContentsMargins(18, 16, 18, 16);
    auto* ob_title = new QLabel("Onboard Features");
    ob_title->setObjectName("SectionTitle");
    obl->addWidget(ob_title);
    auto* ob_form = new QFormLayout();
    onboard_mem_lbl_ = new QLabel();
    onboard_profiles_lbl_ = new QLabel();
    onboard_feats_lbl_ = new QLabel();
    onboard_feats_lbl_->setWordWrap(true);
    ob_form->addRow("Onboard Memory:", onboard_mem_lbl_);
    ob_form->addRow("Hardware Profiles:", onboard_profiles_lbl_);
    ob_form->addRow("Firmware Capabilities:", onboard_feats_lbl_);
    obl->addLayout(ob_form);
    root->addWidget(ob_sheet);

    // 4. Maintenance
    auto* mt_sheet = make_sheet("M3Sheet");
    auto* mtl = new QVBoxLayout(mt_sheet);
    mtl->setContentsMargins(18, 16, 18, 16);
    mtl->setSpacing(10);
    auto* mt_title = new QLabel("Maintenance & Recovery");
    mt_title->setObjectName("SectionTitle");
    mtl->addWidget(mt_title);
    maint_actions_wrap_ = new QWidget();
    maint_flow_ = new perry::ui::FlowLayout(maint_actions_wrap_, 0, 8, 8);
    maint_actions_wrap_->setLayout(maint_flow_);
    mtl->addWidget(maint_actions_wrap_);
    packet_log_edit_ = new QTextEdit();
    packet_log_edit_->setReadOnly(true);
    packet_log_edit_->setFontFamily("monospace");
    packet_log_edit_->setMinimumHeight(130);
    mtl->addWidget(packet_log_edit_);
    root->addWidget(mt_sheet);
    root->addStretch(1);

    scroll->setWidget(page);
    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) { refresh(); });
    connect(ctrl_, &AppController::connection_updated, this, &DeviceTab::refresh);
    connect(ctrl_, &AppController::state_changed, this, &DeviceTab::refresh);
}

void DeviceTab::refresh() {
    auto* inst = ctrl_->active_instance();
    if (!inst) return;

    const auto& ci = ctrl_->active_connection();
    const auto& caps = ctrl_->active_capabilities();

    hw_name_lbl_->setText(QString::fromStdString(inst->display_name()));
    hw_vendor_lbl_->setText(
        QString("%1 · %2").arg(QString::fromStdString(inst->manufacturer()),
                               QString::fromStdString(inst->model_number())));

    char ids[64];
    std::snprintf(ids, sizeof(ids), "VID 0x%04x : PID 0x%04x", ci.vid, ci.pid);
    QString id_text = QString::fromUtf8(ids);
    if (!ci.serial.empty()) id_text += " · S/N " + QString::fromStdString(ci.serial);
    hw_ids_lbl_->setText(id_text);
    hw_fw_lbl_->setText(ci.firmware_version.empty() ? "Unknown / Not Reported"
                                                    : QString::fromStdString(ci.firmware_version));
    hw_bus_lbl_->setText(ci.transport_name.empty() ? "HID / USB"
                                                   : QString::fromStdString(ci.transport_name));

    conn_status_lbl_->setText(QString::fromUtf8(perry::sdk::connection_status_label(ci.status).data()));
    conn_transport_lbl_->setText(ci.device_path.empty() ? "Simulated"
                                                        : QString::fromStdString(ci.device_path));
    if (conn_form_) conn_form_->setRowVisible(conn_battery_row_, caps.battery);
    if (caps.battery) {
        conn_battery_lbl_->setText(
            ci.battery_percent ? QString("%1%%2").arg(*ci.battery_percent).arg(ci.charging ? " (Charging)" : "")
                               : "Unavailable");
    }

    auto* fw = inst->firmware_facet();
    if (fw) {
        auto ob = fw->onboard_info();
        onboard_mem_lbl_->setText(ob.has_onboard_memory ? QString::fromStdString(ob.memory_summary)
                                                        : "None (Host-side configuration)");
        onboard_profiles_lbl_->setText(
            ob.onboard_profile_slots > 0
                ? QString("%1 Onboard Slot(s)").arg(ob.onboard_profile_slots)
                : "Host-side profiles only");
        QStringList fl;
        for (const auto& fc : ob.firmware_capabilities) fl << QString::fromStdString(fc);
        onboard_feats_lbl_->setText(fl.isEmpty() ? "Standard HID" : fl.join(" · "));
    } else {
        onboard_mem_lbl_->setText("Host-side only");
        onboard_profiles_lbl_->setText("Host-side profiles only");
        onboard_feats_lbl_->setText("Standard peripheral protocol");
    }

    clear_layout(maint_flow_);
    if (fw) {
        auto* pull_b = new QPushButton("Pull from Device");
        pull_b->setObjectName("TonalBtn");
        connect(pull_b, &QPushButton::clicked, this, [this]() { ctrl_->pull_state_from_device(); });
        maint_flow_->addWidget(pull_b);

        auto* diag_b = new QPushButton("Run Diagnostics");
        diag_b->setObjectName("GhostBtn");
        connect(diag_b, &QPushButton::clicked, this, [this]() {
            auto rep = ctrl_->run_device_diagnostics();
            diag_summary_lbl_->setText(QString::fromStdString(rep.summary));
            packet_log_edit_->setPlainText(QString::fromStdString(rep.packet_log));
        });
        maint_flow_->addWidget(diag_b);

        auto* dry_b = new QPushButton("Dry-Run Plan");
        dry_b->setObjectName("GhostBtn");
        connect(dry_b, &QPushButton::clicked, this, [this]() {
            packet_log_edit_->setPlainText(QString::fromStdString(ctrl_->build_dry_run_summary()));
        });
        maint_flow_->addWidget(dry_b);

        for (const auto& ma : fw->maintenance_actions()) {
            auto* b = new QPushButton(QString::fromStdString(ma.label));
            b->setObjectName(ma.destructive ? "DangerBtn" : "GhostBtn");
            b->setToolTip(QString::fromStdString(ma.description));
            const std::string aid = ma.id;
            const bool dest = ma.destructive;
            const QString lbl = QString::fromStdString(ma.label);
            connect(b, &QPushButton::clicked, this, [this, aid, dest, lbl]() {
                if (dest && QMessageBox::question(this, lbl, "Run hardware recovery action?") !=
                                QMessageBox::Yes) {
                    return;
                }
                ctrl_->run_maintenance_action(aid);
            });
            maint_flow_->addWidget(b);
        }
    }
}

}  // namespace perry::app
