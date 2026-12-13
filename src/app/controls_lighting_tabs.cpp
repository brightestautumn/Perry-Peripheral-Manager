#include "workspace_tabs.hpp"

#include <QColorDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "perry_ui/icons.hpp"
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
        if (QLayout* sub = item->layout()) {
            clear_layout(sub);
        }
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }
}

}  // namespace

const nlohmann::json* json_at_path(const nlohmann::json& root, const std::string& path) {
    const nlohmann::json* cur = &root;
    std::size_t start = 0;
    while (start < path.size()) {
        std::size_t dot = path.find('.', start);
        std::string key = (dot == std::string::npos) ? path.substr(start) : path.substr(start, dot - start);
        if (!cur->is_object() || !cur->contains(key)) return nullptr;
        cur = &cur->at(key);
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return cur;
}

void set_json_at_path(nlohmann::json& root, const std::string& path, const nlohmann::json& value) {
    nlohmann::json* cur = &root;
    std::size_t start = 0;
    while (start < path.size()) {
        std::size_t dot = path.find('.', start);
        std::string key = (dot == std::string::npos) ? path.substr(start) : path.substr(start, dot - start);
        if (dot == std::string::npos) {
            if (!cur->is_object()) *cur = nlohmann::json::object();
            (*cur)[key] = value;
            return;
        }
        if (!cur->is_object()) *cur = nlohmann::json::object();
        if (!cur->contains(key) || !(*cur)[key].is_object()) {
            (*cur)[key] = nlohmann::json::object();
        }
        cur = &((*cur)[key]);
        start = dot + 1;
    }
}

// ============================================================================
// ControlsTab — Layered Interactive Device Canvas + Contextual Panel
// ============================================================================

ControlsTab::ControlsTab(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* container = new QWidget();
    split_grid_ = new QGridLayout(container);
    split_grid_->setContentsMargins(20, 10, 20, 76);
    split_grid_->setSpacing(16);

    // Centerpiece Interactive Layered SVG Stage
    stage_sheet_ = make_sheet("M3DeviceStage");
    auto* sl = new QVBoxLayout(stage_sheet_);
    sl->setContentsMargins(16, 14, 16, 16);
    sl->setSpacing(10);

    finish_row_ = new QWidget(stage_sheet_);
    finish_layout_ = new QHBoxLayout(finish_row_);
    finish_layout_->setContentsMargins(0, 0, 0, 0);
    finish_layout_->setSpacing(8);
    finish_row_->setVisible(false);
    sl->addWidget(finish_row_);

    canvas_ = new perry::ui::DeviceCanvasWidget(stage_sheet_);
    canvas_->set_mode(perry::ui::DeviceCanvasWidget::CanvasMode::Controls);
    canvas_->setMinimumHeight(450);
    sl->addWidget(canvas_, 1);

    // Right Column: Quick Profile Presets + Contextual Inspector Sheet
    inspector_host_ = new QWidget();
    inspector_host_->setMinimumWidth(280);
    inspector_host_->setMaximumWidth(370);
    auto* ihl = new QVBoxLayout(inspector_host_);
    ihl->setContentsMargins(0, 0, 0, 0);
    ihl->setSpacing(12);

    presets_sheet_ = make_sheet("M3Sheet");
    auto* prl = new QVBoxLayout(presets_sheet_);
    prl->setContentsMargins(16, 14, 16, 14);
    prl->setSpacing(8);
    auto* pr_title = new QLabel("Profile Presets");
    pr_title->setObjectName("SectionTitle");
    prl->addWidget(pr_title);
    auto* pr_wrap = new QWidget();
    presets_flow_ = new perry::ui::FlowLayout(pr_wrap, 0, 8, 8);
    pr_wrap->setLayout(presets_flow_);
    prl->addWidget(pr_wrap);
    presets_sheet_->setVisible(false);
    ihl->addWidget(presets_sheet_);

    inspector_sheet_ = make_sheet("M3Sheet");
    inspector_layout_ = new QVBoxLayout(inspector_sheet_);
    inspector_layout_->setContentsMargins(18, 16, 18, 16);
    inspector_layout_->setSpacing(12);
    ihl->addWidget(inspector_sheet_, 1);

    scroll->setWidget(container);
    update_split_layout();

    connect(canvas_, &perry::ui::DeviceCanvasWidget::control_clicked, this,
            [this](const QString& cid) {
                selected_control_id_ = cid.toStdString();
                rebuild_context_panel();
            });
    connect(canvas_, &perry::ui::DeviceCanvasWidget::background_clicked, this, [this]() {
        selected_control_id_.clear();
        rebuild_context_panel();
    });
    connect(ctrl_, &AppController::state_changed, this, &ControlsTab::refresh);
    connect(ctrl_, &AppController::preferences_changed, this,
            [this](const perry::sdk::AppPreferences& prefs) {
                canvas_->set_animations_enabled(prefs.animations);
            });
    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) {
        selected_control_id_.clear();
        if (auto* inst = ctrl_->active_instance()) {
            if (auto* cf = inst->controls_facet()) {
                auto d = cf->controls_descriptor();
                if (d.remap_allowed && !d.inputs.empty()) {
                    for (const auto& inp : d.inputs) {
                        if (inp.programmable) {
                            selected_control_id_ = inp.id;
                            break;
                        }
                    }
                }
            }
        }
        refresh();
    });
}

void ControlsTab::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update_split_layout();
}

void ControlsTab::update_split_layout() {
    if (!split_grid_ || !stage_sheet_ || !inspector_host_) return;
    split_grid_->removeWidget(stage_sheet_);
    split_grid_->removeWidget(inspector_host_);
    const bool stacked = width() < 780;
    if (stacked) {
        inspector_host_->setMaximumWidth(16777215);
        split_grid_->addWidget(stage_sheet_, 0, 0);
        split_grid_->addWidget(inspector_host_, 1, 0);
        split_grid_->setColumnStretch(0, 1);
        split_grid_->setColumnStretch(1, 0);
    } else {
        inspector_host_->setMaximumWidth(370);
        split_grid_->addWidget(stage_sheet_, 0, 0);
        split_grid_->addWidget(inspector_host_, 0, 1);
        split_grid_->setColumnStretch(0, 1);
        split_grid_->setColumnStretch(1, 0);
    }
}

void ControlsTab::refresh() {
    auto* inst = ctrl_->active_instance();
    if (!inst) return;
    canvas_->set_animations_enabled(ctrl_->preferences().animations);
    canvas_->set_category(inst->category());
    canvas_->set_svg_file(QString::fromStdString(ctrl_->active_svg_path()));
    canvas_->set_connected(ctrl_->active_connection().status !=
                           perry::sdk::ConnectionStatus::Disconnected);

    const auto& st = ctrl_->active_state();
    canvas_->set_shell_finish(QString::fromStdString(st.value("shell_finish", "white")));
    if (st.contains("lighting") && st["lighting"].is_object()) {
        const auto& lt = st["lighting"];
        QColor lcol(QString::fromStdString(lt.value("color", "#0077FF")));
        canvas_->set_lighting_preview(
            lcol, {}, QString::fromStdString(lt.value("mode", "single_static")),
            std::max(0.45, lt.value("brightness", 6) / 7.0), 0.0);
    }

    // Optional built-in presets strip
    clear_layout(presets_flow_);
    const auto presets = inst->builtin_presets();
    presets_sheet_->setVisible(!presets.empty());
    for (const auto& [pid, pdata] : presets) {
        std::string pname = pdata.value("name", pid);
        std::string pdesc = pdata.value("description", "");
        auto* pb = new QPushButton(QString::fromStdString(pname));
        pb->setObjectName("PillBtn");
        pb->setToolTip(QString::fromStdString(pdesc));
        pb->setCursor(Qt::PointingHandCursor);
        nlohmann::json pstate = pdata.value("state", nlohmann::json::object());
        connect(pb, &QPushButton::clicked, this, [this, pstate, pname]() {
            if (!pstate.is_object()) return;
            ctrl_->active_state() = pstate;
            ctrl_->mark_state_edited(true);
            emit ctrl_->status_toast("Applied preset: " + QString::fromStdString(pname), false);
        });
        presets_flow_->addWidget(pb);
    }

    // Optional hardware finish selector (when module exposes shell_finishes)
    clear_layout(finish_layout_);
    if (auto* cf = inst->controls_facet()) {
        auto desc = cf->controls_descriptor();
        finish_row_->setVisible(!desc.shell_finishes.empty());
        if (!desc.shell_finishes.empty()) {
            auto* flbl = new QLabel("Finish:");
            flbl->setObjectName("Caption");
            finish_layout_->addWidget(flbl);
            finish_layout_->addStretch(1);
            std::string cur_fin = st.value("shell_finish", desc.shell_finishes.front().first);
            for (const auto& [fid, flabel] : desc.shell_finishes) {
                auto* fb = new QPushButton(QString::fromStdString(flabel));
                fb->setObjectName("PillBtn");
                fb->setCheckable(true);
                fb->setChecked(fid == cur_fin);
                fb->setCursor(Qt::PointingHandCursor);
                std::string target_fid = fid;
                connect(fb, &QPushButton::clicked, this, [this, target_fid]() {
                    ctrl_->active_state()["shell_finish"] = target_fid;
                    ctrl_->mark_state_edited(false);
                });
                finish_layout_->addWidget(fb);
            }
        }

        auto binds = cf->read_bindings(ctrl_->active_state());
        canvas_->set_controls(desc.inputs, binds);
        if (!selected_control_id_.empty()) {
            bool still = std::any_of(desc.inputs.begin(), desc.inputs.end(),
                                     [&](const auto& i) { return i.id == selected_control_id_; });
            if (!still) selected_control_id_.clear();
        }
        canvas_->set_selected_control(QString::fromStdString(selected_control_id_));
    } else {
        finish_row_->setVisible(false);
        canvas_->set_controls({}, {});
    }
    rebuild_context_panel();
}

void ControlsTab::rebuild_context_panel() {
    clear_layout(inspector_layout_);
    auto* inst = ctrl_->active_instance();
    auto* cf = inst ? inst->controls_facet() : nullptr;

    if (!cf) {
        auto* lbl = new QLabel("This device does not expose interactive controls.");
        lbl->setObjectName("Caption");
        lbl->setWordWrap(true);
        inspector_layout_->addWidget(lbl);
        inspector_layout_->addStretch(1);
        return;
    }

    const auto desc = cf->controls_descriptor();
    const auto binds = cf->read_bindings(ctrl_->active_state());

    // Keyboard boundary enforcement (no keyboard remapping — keyd owns it!)
    if (!desc.policy_notice.empty() || inst->category() == perry::sdk::DeviceCategory::Keyboard) {
        auto* notice = make_sheet("M3SubSheet");
        auto* nl = new QVBoxLayout(notice);
        nl->setContentsMargins(12, 10, 12, 10);
        auto* nt = new QLabel(
            desc.policy_notice.empty()
                ? "System-level keyboard remapping is managed externally by keyd. Perry provides layout inspection and hardware settings only."
                : QString::fromStdString(desc.policy_notice));
        nt->setObjectName("Caption");
        nt->setWordWrap(true);
        nl->addWidget(nt);
        inspector_layout_->addWidget(notice);
    }

    const perry::sdk::ControlInputSpec* sel_spec = nullptr;
    for (const auto& inp : desc.inputs) {
        if (inp.id == selected_control_id_) {
            sel_spec = &inp;
            break;
        }
    }

    if (!sel_spec) {
        auto* title = new QLabel("Physical Inputs");
        title->setObjectName("SectionTitle");
        auto* hint = new QLabel("Select a component on the device canvas or below to inspect or assign actions.");
        hint->setObjectName("Caption");
        hint->setWordWrap(true);
        inspector_layout_->addWidget(title);
        inspector_layout_->addWidget(hint);

        auto* list_wrap = new QWidget();
        auto* flow = new perry::ui::FlowLayout(list_wrap, 0, 6, 6);
        for (const auto& inp : desc.inputs) {
            std::string cur_lbl = inp.programmable ? "Default" : "Fixed";
            for (const auto& b : binds) {
                if (b.control_id == inp.id) {
                    cur_lbl = b.label;
                    break;
                }
            }
            auto* chip = new QPushButton(
                QString("%1 · %2").arg(QString::fromStdString(inp.label),
                                       QString::fromStdString(cur_lbl)));
            chip->setObjectName("PillBtn");
            chip->setCursor(Qt::PointingHandCursor);
            const std::string cid = inp.id;
            connect(chip, &QPushButton::clicked, this, [this, cid]() {
                selected_control_id_ = cid;
                canvas_->set_selected_control(QString::fromStdString(cid));
                rebuild_context_panel();
            });
            flow->addWidget(chip);
        }
        inspector_layout_->addWidget(list_wrap);
        inspector_layout_->addStretch(1);
        return;
    }

    int ctrl_num = 1;
    for (int i = 0; i < static_cast<int>(desc.inputs.size()); ++i) {
        if (desc.inputs[static_cast<std::size_t>(i)].id == sel_spec->id) {
            ctrl_num = i + 1;
            break;
        }
    }

    auto* hdr_row = new QHBoxLayout();
    auto* c_title = new QLabel(
        QString("%1 · %2").arg(ctrl_num, 2, 10, QChar('0'))
            .arg(QString::fromStdString(sel_spec->label)));
    c_title->setObjectName("SectionTitle");
    auto* reset_btn = new QPushButton("Reset");
    reset_btn->setObjectName("GhostBtn");
    reset_btn->setCursor(Qt::PointingHandCursor);
    reset_btn->setVisible(desc.remap_allowed && sel_spec->programmable &&
                          !desc.available_actions.empty());
    auto* back_btn = new QPushButton("All");
    back_btn->setObjectName("GhostBtn");
    back_btn->setCursor(Qt::PointingHandCursor);
    hdr_row->addWidget(c_title, 1);
    hdr_row->addWidget(reset_btn);
    hdr_row->addWidget(back_btn);
    inspector_layout_->addLayout(hdr_row);
    connect(back_btn, &QPushButton::clicked, this, [this]() {
        selected_control_id_.clear();
        canvas_->set_selected_control("");
        rebuild_context_panel();
    });
    connect(reset_btn, &QPushButton::clicked, this, [this, cf, sel_spec]() {
        if (!ctrl_->active_instance()) return;
        const auto def_binds = cf->read_bindings(ctrl_->active_instance()->default_state());
        for (const auto& db : def_binds) {
            if (db.control_id == sel_spec->id) {
                cf->write_binding(ctrl_->active_state(), sel_spec->id, db);
                ctrl_->mark_state_edited(false);
                return;
            }
        }
    });

    if (!sel_spec->physical_summary.empty()) {
        auto* sum = new QLabel(QString::fromStdString(sel_spec->physical_summary));
        sum->setObjectName("Caption");
        sum->setWordWrap(true);
        inspector_layout_->addWidget(sum);
    }

    // Do NOT show remapping actions for non-programmable controls or keyboards!
    if (!desc.remap_allowed || !sel_spec->programmable) {
        auto* ro = new QLabel(
            desc.remap_allowed ? "Non-programmable hardware control."
                               : "Read-only physical key (remapping handled by keyd).");
        ro->setObjectName("Caption");
        ro->setWordWrap(true);
        inspector_layout_->addWidget(ro);
        inspector_layout_->addStretch(1);
        return;
    }

    perry::sdk::ControlBindingState cur_bind{sel_spec->id, "", "", "Unassigned"};
    for (const auto& b : binds) {
        if (b.control_id == sel_spec->id) {
            cur_bind = b;
            break;
        }
    }

    auto* cur_box = make_sheet("M3SubSheet");
    auto* cbl = new QVBoxLayout(cur_box);
    cbl->setContentsMargins(12, 10, 12, 10);
    auto* cap = new QLabel("Current Assignment");
    cap->setObjectName("Caption");
    auto* val = new QLabel(QString::fromStdString(cur_bind.label));
    val->setObjectName("SubHeading");
    cbl->addWidget(cap);
    cbl->addWidget(val);
    inspector_layout_->addWidget(cur_box);

    auto* act_lbl = new QLabel("Assign Action");
    act_lbl->setObjectName("SubHeading");
    inspector_layout_->addWidget(act_lbl);

    auto* dd = new perry::ui::MaterialDropdown();
    dd->setSearchPlaceholder("Search actions...");
    int sel_idx = -1;
    std::vector<perry::sdk::ControlBindingState> opt_binds;

    for (const auto& opt : desc.available_actions) {
        QString disp = QString("[%1] %2").arg(QString::fromStdString(opt.category),
                                              QString::fromStdString(opt.label));
        perry::sdk::ControlBindingState b{sel_spec->id, opt.kind, opt.action, opt.label};
        if (b.kind == cur_bind.kind && b.action == cur_bind.action) {
            sel_idx = static_cast<int>(opt_binds.size());
        }
        opt_binds.push_back(std::move(b));
        dd->addItem(disp);
    }

    // Compatible Macros appended ONLY if control allows macros
    if (sel_spec->supports_macros) {
        const auto& macs = ctrl_->macros();
        for (int mi = 0; mi < static_cast<int>(macs.size()); ++mi) {
            const auto& m = macs[static_cast<std::size_t>(mi)];
            perry::sdk::ControlBindingState b{sel_spec->id, "macro", std::to_string(mi), m.name};
            if (cur_bind.kind == "macro" && cur_bind.action == b.action) {
                sel_idx = static_cast<int>(opt_binds.size());
            }
            opt_binds.push_back(std::move(b));
            dd->addItem(QString("[Macro] %1").arg(QString::fromStdString(m.name)));
        }
    }

    if (sel_idx >= 0) dd->setCurrentIndex(sel_idx);
    inspector_layout_->addWidget(dd);

    connect(dd, &perry::ui::MaterialDropdown::currentIndexChanged, this,
            [this, cf, opt_binds](int idx) {
                if (idx < 0 || idx >= static_cast<int>(opt_binds.size())) return;
                cf->write_binding(ctrl_->active_state(), selected_control_id_,
                                  opt_binds[static_cast<std::size_t>(idx)]);
                ctrl_->mark_state_edited(false);
            });

    inspector_layout_->addStretch(1);
}

// ============================================================================
// LightingTab — Enlarged Preview + Wheel + Vertical Level & Speed + Custom Palette
// ============================================================================

LightingTab::LightingTab(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* container = new QWidget();
    split_grid_ = new QGridLayout(container);
    split_grid_->setContentsMargins(20, 12, 20, 74);
    split_grid_->setSpacing(16);

    // Left: Larger Live Device Lighting Preview pinned cleanly at top
    stage_sheet_ = make_sheet("M3DeviceStage");
    stage_sheet_->setMinimumWidth(260);
    auto* sl = new QVBoxLayout(stage_sheet_);
    sl->setContentsMargins(16, 16, 16, 16);
    preview_canvas_ = new perry::ui::DeviceCanvasWidget(stage_sheet_);
    preview_canvas_->set_mode(perry::ui::DeviceCanvasWidget::CanvasMode::LightingPreview);
    preview_canvas_->setFixedHeight(455);
    sl->addWidget(preview_canvas_, 1);

    // Right: Minimal Expressive Lighting Stack (Color Wheel prominent near top + Effects + Palette)
    right_wrap_ = new QWidget();
    auto* rl = new QVBoxLayout(right_wrap_);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(14);

    // 1. Master enable + conditional zone selector
    auto* head_sheet = make_sheet("M3Sheet");
    auto* hsl = new QVBoxLayout(head_sheet);
    hsl->setContentsMargins(16, 12, 16, 12);
    hsl->setSpacing(10);
    enabled_switch_ = new perry::ui::MaterialSwitch("Device Lighting Enabled");
    hsl->addWidget(enabled_switch_);

    zone_bar_ = new QWidget();
    zone_bar_layout_ = new QHBoxLayout(zone_bar_);
    zone_bar_layout_->setContentsMargins(0, 0, 0, 0);
    zone_bar_layout_->setSpacing(6);
    zone_bar_->setVisible(false);
    hsl->addWidget(zone_bar_);
    rl->addWidget(head_sheet);

    // 2. Color Wheel + Vertical Level & Speed side-by-side + Custom Entries
    auto* color_sheet = make_sheet("M3Sheet");
    auto* csl = new QVBoxLayout(color_sheet);
    csl->setContentsMargins(16, 14, 16, 14);
    csl->setSpacing(12);
    wheel_panel_ = new perry::ui::PerryColorWheelPanel();
    csl->addWidget(wheel_panel_);

    dir_row_ = new QWidget();
    auto* drl = new QHBoxLayout(dir_row_);
    drl->setContentsMargins(0, 0, 0, 0);
    drl->setSpacing(8);
    dir_fwd_btn_ = new QPushButton("Forward / CW");
    dir_fwd_btn_->setObjectName("PillBtn");
    dir_fwd_btn_->setCheckable(true);
    dir_rev_btn_ = new QPushButton("Reverse / CCW");
    dir_rev_btn_->setObjectName("PillBtn");
    dir_rev_btn_->setCheckable(true);
    sym_switch_ = new perry::ui::MaterialSwitch("Symmetric");
    drl->addWidget(new QLabel("Direction:"));
    drl->addWidget(dir_fwd_btn_);
    drl->addWidget(dir_rev_btn_);
    drl->addStretch(1);
    drl->addWidget(sym_switch_);
    csl->addWidget(dir_row_);
    rl->addWidget(color_sheet);

    // 3. Custom Palette Slots (M3 Expressive, variable count)
    palette_wrap_ = make_sheet("M3Sheet");
    auto* pwl = new QVBoxLayout(palette_wrap_);
    pwl->setContentsMargins(16, 14, 16, 14);
    pwl->setSpacing(10);
    auto* p_lbl = new QLabel("Custom Palette Entries (Tap dot to include · Tap tile to edit color)");
    p_lbl->setObjectName("SectionTitle");
    custom_palette_ = new perry::ui::CustomPaletteWidget();
    pwl->addWidget(p_lbl);
    pwl->addWidget(custom_palette_);
    rl->addWidget(palette_wrap_);

    // 4. Square Effects Grid
    effects_wrap_ = make_sheet("M3Sheet");
    auto* ewl = new QVBoxLayout(effects_wrap_);
    ewl->setContentsMargins(16, 14, 16, 14);
    ewl->setSpacing(10);
    auto* e_title = new QLabel("Lighting Effects");
    e_title->setObjectName("SectionTitle");
    ewl->addWidget(e_title);
    auto* flow_host = new QWidget();
    effects_flow_ = new perry::ui::FlowLayout(flow_host, 0, 10, 10);
    flow_host->setLayout(effects_flow_);
    ewl->addWidget(flow_host);
    rl->addWidget(effects_wrap_);
    rl->addStretch(1);

    scroll->setWidget(container);
    update_split_layout();

    anim_clock_.start();
    anim_timer_ = new QTimer(this);
    anim_timer_->setInterval(33);
    connect(anim_timer_, &QTimer::timeout, this, [this]() {
        if (!isVisible()) return;
        double sec = ctrl_->preferences().animations ? (anim_clock_.elapsed() / 1000.0) : 0.0;
        for (auto* c : effect_cards_) c->advance_frame(sec);
        const auto& st = ctrl_->active_state();
        if (st.contains("lighting")) {
            const auto& lt = st["lighting"];
            QColor col(QString::fromStdString(lt.value("color", "#0077FF")));
            QVector<QColor> pal;
            if (lt.contains("user_colors") && lt["user_colors"].is_array()) {
                for (const auto& s : lt["user_colors"]) {
                    pal.push_back(QColor(QString::fromStdString(s.get<std::string>())));
                }
            }
            preview_canvas_->set_lighting_preview(
                col, pal, QString::fromStdString(lt.value("mode", "static")),
                lt.value("brightness", 6) / 7.0, sec);
        }
    });
    anim_timer_->start();

    connect(enabled_switch_, &QAbstractButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        apply_effect(on ? (last_active_effect_id_.empty() ? "single_static" : last_active_effect_id_)
                        : "off");
    });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::color_changed, this,
            [this](const QColor& col) {
                if (syncing_) return;
                std::string hex = col.name(QColor::HexRgb).toStdString();
                auto& lt = ctrl_->active_state()["lighting"];
                std::string cur_mode = lt.value("mode", "single_static");
                auto* lf = ctrl_->active_instance() ? ctrl_->active_instance()->lighting_facet()
                                                    : nullptr;
                bool use_pal = false;
                if (lf) {
                    for (const auto& e : lf->lighting_descriptor().effects) {
                        if (e.id == cur_mode) use_pal = e.uses_palette;
                    }
                }
                if (use_pal && lt.contains("user_colors") && lt["user_colors"].is_array() &&
                    active_palette_slot_ < static_cast<int>(lt["user_colors"].size())) {
                    lt["user_colors"][static_cast<std::size_t>(active_palette_slot_)] = hex;
                } else {
                    lt["color"] = hex;
                }
                update_live_readout(col);
                ctrl_->mark_state_edited(true);
            });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::level_changed, this, [this](int lvl) {
        if (syncing_) return;
        ctrl_->active_state()["lighting"]["brightness"] = lvl;
        ctrl_->mark_state_edited(true);
    });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::speed_changed, this, [this](int spd) {
        if (syncing_) return;
        ctrl_->active_state()["lighting"]["speed"] = spd;
        ctrl_->mark_state_edited(true);
    });

    connect(dir_fwd_btn_, &QPushButton::clicked, this, [this]() {
        if (syncing_) return;
        ctrl_->active_state()["lighting"]["direction"] = 0;
        ctrl_->mark_state_edited(true);
    });
    connect(dir_rev_btn_, &QPushButton::clicked, this, [this]() {
        if (syncing_) return;
        ctrl_->active_state()["lighting"]["direction"] = 1;
        ctrl_->mark_state_edited(true);
    });
    connect(sym_switch_, &QAbstractButton::toggled, this, [this](bool on) {
        if (syncing_) return;
        ctrl_->active_state()["lighting"]["symmetry"] = on;
        ctrl_->mark_state_edited(true);
    });

    connect(custom_palette_, &perry::ui::CustomPaletteWidget::slot_selected, this, [this](int i) {
        active_palette_slot_ = i;
        refresh();
    });
    connect(custom_palette_, &perry::ui::CustomPaletteWidget::slot_toggled, this,
            [this](int i, bool inc) {
                auto& lt = ctrl_->active_state()["lighting"];
                std::uint32_t mask = lt.value("user_color_mask", 0x7FU);
                if (inc) mask |= (1U << i);
                else {
                    std::uint32_t next = mask & ~(1U << i);
                    if (next == 0) {
                        emit ctrl_->status_toast("Keep at least one active palette slot", true);
                        return;
                    }
                    mask = next;
                }
                lt["user_color_mask"] = mask;
                ctrl_->mark_state_edited(true);
            });
    connect(custom_palette_, &perry::ui::CustomPaletteWidget::add_slot_requested, this, [this]() {
        auto& cols = ctrl_->active_state()["lighting"]["user_colors"];
        if (cols.is_array()) {
            cols.push_back("#8AB4F8");
            ctrl_->mark_state_edited(true);
        }
    });
    connect(custom_palette_, &perry::ui::CustomPaletteWidget::remove_slot_requested, this, [this]() {
        auto& cols = ctrl_->active_state()["lighting"]["user_colors"];
        if (cols.is_array() && cols.size() > 1) {
            cols.erase(cols.end() - 1);
            active_palette_slot_ = std::min(active_palette_slot_, static_cast<int>(cols.size()) - 1);
            ctrl_->mark_state_edited(true);
        }
    });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::preset_selected, this,
            [this](const std::string& pid) {
                if (syncing_ || !ctrl_->active_instance()) return;
                auto* lf = ctrl_->active_instance()->lighting_facet();
                if (!lf) return;
                const auto desc = lf->lighting_descriptor();
                perry::sdk::ColorPreset chosen;
                bool found = false;
                for (const auto& cp : desc.builtin_presets) {
                    if (cp.id == pid) {
                        chosen = cp;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    for (const auto& cp : ctrl_->active_module_data().color_presets) {
                        if (cp.id == pid) {
                            chosen = cp;
                            found = true;
                            break;
                        }
                    }
                }
                if (!found) return;
                active_preset_id_ = pid;
                auto& l_json = ctrl_->active_state()["lighting"];
                l_json["color"] = chosen.primary_color;
                if (!chosen.palette.empty()) l_json["user_colors"] = chosen.palette;
                l_json["user_color_mask"] = chosen.enabled_mask;
                ctrl_->mark_state_edited(true);
            });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::save_preset_requested, this, [this]() {
        bool ok = false;
        QString nm = QInputDialog::getText(this, "Save Device Color Preset", "Preset name:",
                                           QLineEdit::Normal, "My Preset", &ok);
        if (!ok || nm.trimmed().isEmpty()) return;
        const auto& lt = ctrl_->active_state().value("lighting", nlohmann::json::object());
        std::vector<std::string> pal;
        if (lt.contains("user_colors") && lt["user_colors"].is_array()) {
            for (const auto& s : lt["user_colors"]) pal.push_back(s.get<std::string>());
        }
        ctrl_->save_color_preset(nm.trimmed().toStdString(), lt.value("color", "#0077FF"), pal,
                                 lt.value("user_color_mask", 0x7FU));
        const auto& saved = ctrl_->active_module_data().color_presets;
        if (!saved.empty()) active_preset_id_ = saved.back().id;
        refresh();
    });

    connect(wheel_panel_, &perry::ui::PerryColorWheelPanel::delete_preset_requested, this,
            [this](const std::string& pid) {
                ctrl_->delete_color_preset(pid);
                if (active_preset_id_ == pid) active_preset_id_.clear();
                refresh();
            });

    connect(preview_canvas_, &perry::ui::DeviceCanvasWidget::reactive_toggled, this,
            [this](int idx) {
                auto& lt = ctrl_->active_state()["lighting"];
                std::uint32_t mask = lt.value("react_button_mask", 0x3FU);
                std::uint32_t next = mask ^ (1U << idx);
                if (next == 0) {
                    emit ctrl_->status_toast("Keep at least one reactive trigger button", true);
                    return;
                }
                lt["react_button_mask"] = next;
                ctrl_->mark_state_edited(true);
            });

    connect(ctrl_, &AppController::state_changed, this, &LightingTab::refresh);
    connect(ctrl_, &AppController::workspace_opened, this, [this](const QString&) { refresh(); });
}

void LightingTab::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update_split_layout();
}

void LightingTab::update_split_layout() {
    if (!split_grid_ || !stage_sheet_ || !right_wrap_) return;
    split_grid_->removeWidget(stage_sheet_);
    split_grid_->removeWidget(right_wrap_);
    if (width() < 740) {
        split_grid_->addWidget(stage_sheet_, 0, 0);
        split_grid_->addWidget(right_wrap_, 1, 0);
        split_grid_->setColumnStretch(0, 1);
        split_grid_->setColumnStretch(1, 0);
    } else {
        split_grid_->addWidget(stage_sheet_, 0, 0, Qt::AlignTop);
        split_grid_->addWidget(right_wrap_, 0, 1);
        split_grid_->setColumnStretch(0, 4);
        split_grid_->setColumnStretch(1, 6);
    }
}

void LightingTab::apply_effect(const std::string& effect_id) {
    if (effect_id != "off") last_active_effect_id_ = effect_id;
    ctrl_->active_state()["lighting"]["mode"] = effect_id;
    ctrl_->mark_state_edited(true);
}

void LightingTab::update_live_readout(const QColor& col) {
    auto* lf = ctrl_->active_instance() ? ctrl_->active_instance()->lighting_facet() : nullptr;
    if (!lf) return;
    auto prev = lf->describe_live_color(ctrl_->active_state(), col.name(QColor::HexRgb).toStdString(),
                                        active_palette_slot_);
    const auto& lt = ctrl_->active_state().value("lighting", nlohmann::json::object());
    wheel_panel_->set_state(col, lt.value("brightness", 6), lt.value("speed", 3),
                            QString::fromStdString(prev.hardware_readout));
}

void LightingTab::refresh() {
    auto* inst = ctrl_->active_instance();
    auto* lf = inst ? inst->lighting_facet() : nullptr;
    if (!inst || !lf) return;

    syncing_ = true;
    const auto desc = lf->lighting_descriptor();
    const auto& state = ctrl_->active_state();
    const nlohmann::json lt = state.value("lighting", nlohmann::json::object());

    const std::string svg_path = ctrl_->active_svg_path();
    preview_canvas_->set_animations_enabled(ctrl_->preferences().animations);
    preview_canvas_->set_category(inst->category());
    preview_canvas_->set_svg_file(QString::fromStdString(svg_path));
    preview_canvas_->set_shell_finish(QString::fromStdString(state.value("shell_finish", "white")));
    preview_canvas_->set_connected(ctrl_->active_connection().status !=
                                   perry::sdk::ConnectionStatus::Disconnected);

    if (auto* cf = inst->controls_facet()) {
        preview_canvas_->set_controls(cf->controls_descriptor().inputs, cf->read_bindings(state));
    }

    const std::string mode = lt.value("mode", "single_static");
    if (mode != "off") last_active_effect_id_ = mode;
    enabled_switch_->setChecked(mode != "off");

    // Streamline zone bar cleanly when hardware only has 0 or 1 zone
    clear_layout(zone_bar_layout_);
    zone_bar_->setVisible(desc.zones.size() > 1);
    if (desc.zones.size() > 1) {
        if (active_zone_id_.empty()) active_zone_id_ = desc.zones.front().id;
        for (const auto& z : desc.zones) {
            auto* zb = new QPushButton(QString::fromStdString(z.name));
            zb->setObjectName("PillBtn");
            zb->setCheckable(true);
            zb->setChecked(z.id == active_zone_id_);
            const std::string zid = z.id;
            connect(zb, &QPushButton::clicked, this, [this, zid]() {
                active_zone_id_ = zid;
                refresh();
            });
            zone_bar_layout_->addWidget(zb);
        }
        zone_bar_layout_->addStretch(1);
    }

    // Active effect spec lookup
    perry::sdk::LightingEffectSpec active_spec;
    for (const auto& e : desc.effects) {
        if (e.id == mode) {
            active_spec = e;
            break;
        }
    }

    preview_canvas_->set_reactive_mask(lt.value("react_button_mask", 0x3FU),
                                       active_spec.uses_reactive_mask);

    // Rebuild Square Effect Cards
    clear_layout(effects_flow_);
    effect_cards_.clear();
    QColor cur_col(QString::fromStdString(lt.value("color", "#0077FF")));
    QVector<QColor> pal_qcolors;
    std::vector<std::string> pal_strs;
    if (lt.contains("user_colors") && lt["user_colors"].is_array()) {
        for (const auto& s : lt["user_colors"]) {
            std::string hs = s.get<std::string>();
            pal_strs.push_back(hs);
            pal_qcolors.push_back(QColor(QString::fromStdString(hs)));
        }
    }

    for (const auto& ef : desc.effects) {
        auto* card = new perry::ui::EffectPreviewCard(ef);
        card->set_svg_path(QString::fromStdString(svg_path), desc.miniature_svg_highlights);
        card->set_shell_finish(QString::fromStdString(state.value("shell_finish", "white")));
        card->set_selected(ef.id == mode);
        card->set_preview_colors(cur_col, pal_qcolors);
        connect(card, &perry::ui::EffectPreviewCard::clicked, this, &LightingTab::apply_effect);
        effects_flow_->addWidget(card);
        effect_cards_.push_back(card);
    }

    // Configure Wheel & Sliders
    QColor wheel_target = cur_col;
    if (active_spec.uses_palette && !pal_qcolors.isEmpty()) {
        active_palette_slot_ =
            std::clamp(active_palette_slot_, 0, static_cast<int>(pal_qcolors.size()) - 1);
        wheel_target = pal_qcolors[active_palette_slot_];
    }
    auto prev = lf->describe_live_color(
        state, wheel_target.name(QColor::HexRgb).toStdString(), active_palette_slot_);
    wheel_panel_->setVisible(active_spec.uses_color || active_spec.uses_brightness ||
                             active_spec.uses_speed);
    wheel_panel_->set_descriptor(desc.color_range, desc.min_brightness, desc.max_brightness,
                                 desc.min_speed, desc.max_speed, active_spec.uses_speed);
    wheel_panel_->set_state(wheel_target, lt.value("brightness", 6), lt.value("speed", 3),
                            QString::fromStdString(prev.hardware_readout));

    // Direction controls
    dir_row_->setVisible(active_spec.uses_direction);
    dir_fwd_btn_->setChecked(lt.value("direction", 0) == 0);
    dir_rev_btn_->setChecked(lt.value("direction", 0) != 0);
    sym_switch_->setChecked(lt.value("symmetry", true));

    // M3 Expressive Custom Palette Entries
    palette_wrap_->setVisible(desc.supports_palette && active_spec.uses_palette);
    if (palette_wrap_->isVisible()) {
        if (pal_strs.empty() && desc.default_palette_slots > 0) {
            pal_strs.assign(static_cast<std::size_t>(desc.default_palette_slots), "#8AB4F8");
        }
        custom_palette_->set_palette_config(pal_strs, lt.value("user_color_mask", 0x7FU),
                                            active_palette_slot_, desc.palette_variable_size, 1,
                                            std::max(1, desc.max_palette_slots));
    }

    // Per-Device Saved Color Presets -> Top-right dropdown on Color Wheel card
    std::vector<perry::sdk::ColorPreset> all_presets;
    all_presets.reserve(desc.builtin_presets.size() +
                        ctrl_->active_module_data().color_presets.size());
    for (auto cp : desc.builtin_presets) {
        cp.builtin = true;
        all_presets.push_back(std::move(cp));
    }
    const auto& saved_presets = ctrl_->active_module_data().color_presets;
    all_presets.insert(all_presets.end(), saved_presets.begin(), saved_presets.end());
    wheel_panel_->set_presets(all_presets, active_preset_id_);

    syncing_ = false;
}

}  // namespace perry::app
