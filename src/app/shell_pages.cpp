#include "shell_pages.hpp"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QClipboard>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

#include "perry_sdk/log.hpp"
#include "perry_ui/device_canvas.hpp"
#include "perry_ui/icons.hpp"
#include "perry_ui/theme.hpp"

namespace perry::app {

namespace {

QFrame* make_sheet(const char* name = "M3Sheet") {
    auto* f = new QFrame();
    f->setObjectName(name);
    return f;
}

class ClickableModuleCard final : public QFrame {
public:
    ClickableModuleCard(bool enabled, std::function<void()> on_open, QWidget* parent = nullptr)
        : QFrame(parent), enabled_(enabled), on_open_(std::move(on_open)) {
        setObjectName("M3Sheet");
        if (enabled_) setCursor(Qt::PointingHandCursor);
    }

protected:
    void enterEvent(QEnterEvent* event) override {
        QFrame::enterEvent(event);
        if (!enabled_) return;
        setObjectName("M3SubSheet");
        style()->unpolish(this);
        style()->polish(this);
    }

    void leaveEvent(QEvent* event) override {
        QFrame::leaveEvent(event);
        setObjectName("M3Sheet");
        style()->unpolish(this);
        style()->polish(this);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (enabled_ && event->button() == Qt::LeftButton &&
            rect().contains(event->position().toPoint()) && on_open_) {
            on_open_();
            event->accept();
            return;
        }
        QFrame::mouseReleaseEvent(event);
    }

private:
    bool enabled_;
    std::function<void()> on_open_;
};

QFrame* make_setting_tile(perry::ui::IconKind icon_kind,
                          const QString& title,
                          const QString& subtitle,
                          QWidget* trailing,
                          QLabel** out_icon_lbl = nullptr,
                          const char* sheet_name = "M3Sheet") {
    auto* card = make_sheet(sheet_name);
    auto* row = new QHBoxLayout(card);
    row->setContentsMargins(16, 14, 16, 14);
    row->setSpacing(14);

    const auto& pal = perry::ui::current_dynamic_palette();
    auto* badge = make_sheet("M3DeviceStage");
    badge->setFixedSize(38, 38);
    auto* bl = new QVBoxLayout(badge);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setAlignment(Qt::AlignCenter);
    auto* icon_lbl = new QLabel(badge);
    icon_lbl->setAlignment(Qt::AlignCenter);
    icon_lbl->setPixmap(perry::ui::make_icon(icon_kind, pal.primary, 18).pixmap(18, 18));
    bl->addWidget(icon_lbl);
    if (out_icon_lbl) *out_icon_lbl = icon_lbl;

    auto* txt_col = new QVBoxLayout();
    txt_col->setSpacing(2);
    auto* t_lbl = new QLabel(title);
    t_lbl->setObjectName("SubHeading");
    txt_col->addWidget(t_lbl);
    if (!subtitle.isEmpty()) {
        auto* s_lbl = new QLabel(subtitle);
        s_lbl->setObjectName("Caption");
        s_lbl->setWordWrap(true);
        txt_col->addWidget(s_lbl);
    }

    row->addWidget(badge);
    row->addLayout(txt_col, 1);
    if (trailing) row->addWidget(trailing);
    return card;
}

perry::ui::IconKind category_icon(perry::sdk::DeviceCategory c) {
    switch (c) {
        case perry::sdk::DeviceCategory::Mouse: return perry::ui::IconKind::Mouse;
        case perry::sdk::DeviceCategory::Keyboard: return perry::ui::IconKind::Keyboard;
        case perry::sdk::DeviceCategory::Gamepad: return perry::ui::IconKind::Gamepad;
        case perry::sdk::DeviceCategory::Headset: return perry::ui::IconKind::Headset;
        case perry::sdk::DeviceCategory::Other: return perry::ui::IconKind::Peripheral;
    }
    return perry::ui::IconKind::Peripheral;
}

}  // namespace

// ============================================================================
// HomePage
// ============================================================================

HomePage::HomePage(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* page = new QWidget();
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(24, 14, 24, 32);
    root->setSpacing(16);

    // Minimal top action strip
    auto* top_row = new QHBoxLayout();
    top_row->setSpacing(10);
    auto* subtitle = new QLabel("Downloaded peripheral modules and live connections");
    subtitle->setObjectName("Caption");
    auto* add_mod_btn = new QPushButton("Add Modules");
    add_mod_btn->setObjectName("PrimaryBtn");
    add_mod_btn->setIcon(perry::ui::make_icon(perry::ui::IconKind::Add,
                                              perry::ui::current_dynamic_palette().on_primary, 16));
    add_mod_btn->setCursor(Qt::PointingHandCursor);

    auto* settings_btn = new QPushButton("App Settings");
    settings_btn->setObjectName("GhostBtn");
    settings_btn->setIcon(perry::ui::make_icon(perry::ui::IconKind::Settings,
                                               perry::ui::current_dynamic_palette().text, 16));
    settings_btn->setCursor(Qt::PointingHandCursor);

    auto* rescan_btn = new QPushButton("Rescan");
    rescan_btn->setObjectName("GhostBtn");
    rescan_btn->setIcon(perry::ui::make_icon(perry::ui::IconKind::Sync,
                                             perry::ui::current_dynamic_palette().text, 16));
    rescan_btn->setCursor(Qt::PointingHandCursor);

    top_row->addWidget(subtitle);
    top_row->addStretch(1);
    top_row->addWidget(rescan_btn);
    top_row->addWidget(settings_btn);
    top_row->addWidget(add_mod_btn);
    root->addLayout(top_row);

    // Empty onboarding state (0 modules installed by default)
    empty_state_ = make_sheet("M3Sheet");
    auto* el = new QVBoxLayout(empty_state_);
    el->setContentsMargins(32, 40, 32, 40);
    el->setSpacing(12);
    auto* e_title = new QLabel("No peripheral modules installed");
    e_title->setObjectName("SectionTitle");
    e_title->setAlignment(Qt::AlignCenter);
    auto* e_desc = new QLabel(
        "Perry ships cleanly with zero built-in device modules.\n"
        "Import a module folder offline from Perry-Modules/<device-name> or browse online in Extensions.");
    e_desc->setObjectName("Caption");
    e_desc->setWordWrap(true);
    e_desc->setAlignment(Qt::AlignCenter);
    auto* e_actions = new QHBoxLayout();
    e_actions->setAlignment(Qt::AlignCenter);
    auto* e_open_ext = new QPushButton("Open Extensions && Add Module");
    e_open_ext->setObjectName("TonalBtn");
    e_open_ext->setCursor(Qt::PointingHandCursor);
    e_actions->addWidget(e_open_ext);
    el->addWidget(e_title);
    el->addWidget(e_desc);
    el->addLayout(e_actions);
    root->addWidget(empty_state_);

    grid_host_ = new QWidget();
    cards_flow_ = new perry::ui::FlowLayout(grid_host_, 0, 14, 14);
    grid_host_->setLayout(cards_flow_);
    root->addWidget(grid_host_);
    root->addStretch(1);

    scroll->setWidget(page);

    connect(add_mod_btn, &QPushButton::clicked, this, &HomePage::request_open_extensions);
    connect(e_open_ext, &QPushButton::clicked, this, &HomePage::request_open_extensions);
    connect(settings_btn, &QPushButton::clicked, this, &HomePage::request_open_settings);
    connect(rescan_btn, &QPushButton::clicked, ctrl_, &AppController::rescan_modules_and_devices);
    connect(ctrl_, &AppController::modules_changed, this, &HomePage::refresh);
    refresh();
}

void HomePage::refresh() {
    while (QLayoutItem* item = cards_flow_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }

    auto cards = ctrl_->module_cards();
    empty_state_->setVisible(cards.empty());
    grid_host_->setVisible(!cards.empty());

    const auto& pal = perry::ui::current_dynamic_palette();

    for (const auto& info : cards) {
        const bool can_open = info.manifest.enabled && info.abi_error.empty();
        const std::string mod_id = info.manifest.id;

        auto* card = new ClickableModuleCard(
            can_open, [this, mod_id]() { ctrl_->open_module_workspace(mod_id, false); });
        card->setFixedSize(272, 268);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 12, 12, 14);
        cl->setSpacing(10);

        // Read persisted finish colorway for preview accuracy without modifying disk
        std::string card_finish = "white";
        const auto saved =
            ctrl_->storage().load_module_data(info.manifest.id, info.manifest.category);
        for (const auto& prof : saved.profiles) {
            if (prof.id == saved.active_profile_id) {
                card_finish = prof.module_state.value("shell_finish", "white");
                break;
            }
        }

        // Borderless tonal device well
        auto* stage_well = make_sheet("M3DeviceStage");
        stage_well->setMinimumSize(180, 136);
        stage_well->setMaximumHeight(140);
        auto* swl = new QVBoxLayout(stage_well);
        swl->setContentsMargins(8, 8, 8, 8);
        auto* canvas = new perry::ui::DeviceCanvasWidget(stage_well);
        canvas->setAttribute(Qt::WA_TransparentForMouseEvents);
        canvas->set_mode(perry::ui::DeviceCanvasWidget::CanvasMode::ThumbnailOnly);
        canvas->set_category(info.manifest.category);
        canvas->set_svg_file(QString::fromStdString(info.resolved_svg));
        canvas->set_shell_finish(QString::fromStdString(card_finish));
        canvas->set_connected(info.status == perry::sdk::ConnectionStatus::Wired ||
                              info.status == perry::sdk::ConnectionStatus::Wireless);
        swl->addWidget(canvas, 1);
        cl->addWidget(stage_well, 1);

        // Name + category row
        auto* name_row = new QHBoxLayout();
        name_row->setSpacing(6);
        auto* cat_icon = new QLabel();
        cat_icon->setPixmap(
            perry::ui::make_icon(category_icon(info.manifest.category), pal.primary, 16)
                .pixmap(16, 16));
        auto* name_lbl = new QLabel(QString::fromStdString(info.manifest.name));
        name_lbl->setObjectName("SubHeading");
        auto* cat_lbl = new QLabel(QString::fromUtf8(
            perry::sdk::device_category_label(info.manifest.category).data()));
        cat_lbl->setObjectName("Caption");
        name_row->addWidget(cat_icon);
        name_row->addWidget(name_lbl, 1);
        name_row->addWidget(cat_lbl);
        cl->addLayout(name_row);

        // Connection status + single Open action (no Sim button on Home)
        auto* foot = new QHBoxLayout();
        foot->setSpacing(8);
        QString status_q = QString::fromStdString(info.status_text);
        if (info.battery_percent) {
            status_q += QString(" · %1%").arg(*info.battery_percent);
        }
        auto* st_lbl = new QLabel(status_q);
        st_lbl->setObjectName(
            info.status == perry::sdk::ConnectionStatus::Wired ||
                    info.status == perry::sdk::ConnectionStatus::Wireless
                ? "StatusBadgeOk"
                : (info.status == perry::sdk::ConnectionStatus::Error ? "StatusBadgeWarn" : "Caption"));

        auto* open_btn = new QPushButton("Open");
        open_btn->setObjectName("TonalBtn");
        open_btn->setCursor(Qt::PointingHandCursor);
        open_btn->setEnabled(can_open);

        foot->addWidget(st_lbl);
        foot->addStretch(1);
        foot->addWidget(open_btn);
        cl->addLayout(foot);

        connect(open_btn, &QPushButton::clicked, this,
                [this, mod_id]() { ctrl_->open_module_workspace(mod_id, false); });

        cards_flow_->addWidget(card);
    }
}

// ============================================================================
// ExtensionsPage
// ============================================================================

ExtensionsPage::ExtensionsPage(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    net_ = new QNetworkAccessManager(this);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    auto* page = new QWidget();
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(24, 14, 24, 32);
    root->setSpacing(16);

    // Offline local import & udev sheet
    auto* top_sheet = make_sheet("M3Sheet");
    auto* tsl = new QVBoxLayout(top_sheet);
    tsl->setContentsMargins(16, 14, 16, 14);
    tsl->setSpacing(10);

    auto* head = new QHBoxLayout();
    auto* title = new QLabel("Offline Import & Hardware Permissions");
    title->setObjectName("SectionTitle");
    auto* sub = new QLabel("Modules install under ~/.local/share/perry/modules/ and work 100% offline.");
    sub->setObjectName("Caption");
    head->addWidget(title);
    head->addStretch(1);
    head->addWidget(sub);
    tsl->addLayout(head);

    auto* act_row = new QHBoxLayout();
    act_row->setSpacing(10);
    auto* import_btn = new QPushButton("Install from Local Folder (Perry-Modules/<device>)");
    import_btn->setObjectName("PrimaryBtn");
    import_btn->setIcon(perry::ui::make_icon(perry::ui::IconKind::Import,
                                             perry::ui::current_dynamic_palette().on_primary, 16));
    import_btn->setCursor(Qt::PointingHandCursor);

    auto* udev_btn = new QPushButton("Sync udev Rules");
    udev_btn->setObjectName("TonalBtn");
    udev_btn->setCursor(Qt::PointingHandCursor);
    act_row->addWidget(import_btn);
    act_row->addWidget(udev_btn);
    act_row->addStretch(1);
    tsl->addLayout(act_row);
    root->addWidget(top_sheet);

    // Installed modules sheet
    auto* inst_sheet = make_sheet("M3Sheet");
    auto* il = new QVBoxLayout(inst_sheet);
    il->setContentsMargins(16, 14, 16, 14);
    il->setSpacing(10);
    auto* ititle = new QLabel("Installed Modules");
    ititle->setObjectName("SectionTitle");
    il->addWidget(ititle);
    installed_list_layout_ = new QVBoxLayout();
    installed_list_layout_->setSpacing(8);
    il->addLayout(installed_list_layout_);
    root->addWidget(inst_sheet);

    // Online catalog search sheet
    auto* cat_sheet = make_sheet("M3Sheet");
    auto* cl = new QVBoxLayout(cat_sheet);
    cl->setContentsMargins(16, 14, 16, 14);
    cl->setSpacing(10);

    auto* chead = new QHBoxLayout();
    auto* ctitle = new QLabel("Perry-Modules Online Catalog (Internet Required Only to Search)");
    ctitle->setObjectName("SectionTitle");
    chead->addWidget(ctitle);
    chead->addStretch(1);
    cl->addLayout(chead);

    auto* search_row = new QHBoxLayout();
    search_row->setSpacing(8);
    search_edit_ = new QLineEdit();
    search_edit_->setPlaceholderText("Search device name, vendor, or USB ID...");
    cat_filter_ = new perry::ui::MaterialDropdown();
    cat_filter_->addItem("All Categories", "all");
    cat_filter_->addItem("Mice", "mouse");
    cat_filter_->addItem("Keyboards", "keyboard");
    cat_filter_->addItem("Gamepads", "gamepad");
    cat_filter_->addItem("Headsets", "headset");
    auto* search_btn = new QPushButton("Search Online");
    search_btn->setObjectName("TonalBtn");
    search_btn->setCursor(Qt::PointingHandCursor);
    search_row->addWidget(search_edit_, 1);
    search_row->addWidget(cat_filter_);
    search_row->addWidget(search_btn);
    cl->addLayout(search_row);

    catalog_status_lbl_ = new QLabel(
        "Offline-first: Click Search Online when connected to browse Perry-Modules/index.json.");
    catalog_status_lbl_->setObjectName("Caption");
    catalog_status_lbl_->setWordWrap(true);
    cl->addWidget(catalog_status_lbl_);

    catalog_list_layout_ = new QVBoxLayout();
    catalog_list_layout_->setSpacing(8);
    cl->addLayout(catalog_list_layout_);
    root->addWidget(cat_sheet);
    root->addStretch(1);

    scroll->setWidget(page);

    connect(import_btn, &QPushButton::clicked, this, &ExtensionsPage::on_install_local);
    connect(udev_btn, &QPushButton::clicked, this, &ExtensionsPage::on_sync_udev);
    connect(search_btn, &QPushButton::clicked, this, &ExtensionsPage::on_search_catalog);
    connect(ctrl_, &AppController::modules_changed, this, &ExtensionsPage::refresh);
    refresh();
}

void ExtensionsPage::refresh() {
    while (QLayoutItem* item = installed_list_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }

    const auto& mods = ctrl_->registry().modules();
    if (mods.empty()) {
        auto* none = new QLabel("No modules installed yet.");
        none->setObjectName("Caption");
        installed_list_layout_->addWidget(none);
        return;
    }

    for (const auto& rec : mods) {
        const auto& m = rec.manifest;
        auto* row_card = make_sheet("M3SubSheet");
        auto* rl = new QHBoxLayout(row_card);
        rl->setContentsMargins(12, 10, 12, 10);
        rl->setSpacing(12);

        auto* info_col = new QVBoxLayout();
        info_col->setSpacing(2);
        QString title = QString("%1 · v%2").arg(QString::fromStdString(m.name),
                                                QString::fromStdString(m.version));
        auto* t_lbl = new QLabel(title);
        t_lbl->setObjectName("SubHeading");

        QString meta = QString("%1 · %2 · ABI %3 · %4")
                           .arg(QString::fromStdString(m.manufacturer),
                                QString::fromUtf8(perry::sdk::device_category_label(m.category).data()),
                                QString::fromStdString(m.sdk_abi),
                                m.requires_internet ? "Requires Internet" : "Works 100% Offline");
        auto* m_lbl = new QLabel(meta);
        m_lbl->setObjectName("Caption");
        info_col->addWidget(t_lbl);
        info_col->addWidget(m_lbl);

        if (!rec.abi_error.empty()) {
            auto* err = new QLabel(QString::fromStdString(rec.abi_error));
            err->setObjectName("StatusBadgeWarn");
            info_col->addWidget(err);
        }

        auto* en_sw = new perry::ui::MaterialSwitch("Enabled");
        en_sw->setChecked(m.enabled);
        auto* sim_btn = new QPushButton("Simulate");
        sim_btn->setObjectName("TonalBtn");
        sim_btn->setEnabled(m.enabled && rec.abi_error.empty());
        auto* rm_btn = new QPushButton("Remove");
        rm_btn->setObjectName("DangerBtn");

        rl->addLayout(info_col, 1);
        rl->addWidget(en_sw);
        rl->addWidget(sim_btn);
        rl->addWidget(rm_btn);
        installed_list_layout_->addWidget(row_card);

        const std::string id = m.id;
        connect(en_sw, &QAbstractButton::toggled, this,
                [this, id](bool checked) { ctrl_->set_module_enabled(id, checked); });
        connect(sim_btn, &QPushButton::clicked, this,
                [this, id]() { ctrl_->open_module_workspace(id, true); });
        connect(rm_btn, &QPushButton::clicked, this,
                [this, id]() { ctrl_->uninstall_module(id); });
    }
}

void ExtensionsPage::on_install_local() {
    QString dir = QFileDialog::getExistingDirectory(this, "Select Module Directory (manifest.json)");
    if (dir.isEmpty()) return;
    QString msg;
    bool ok = ctrl_->install_module_from_dir(dir.toStdString(), msg);
    emit ctrl_->status_toast(msg, !ok);
}

void ExtensionsPage::on_sync_udev() {
    QString msg;
    bool ok = ctrl_->sync_udev_rules(msg);
    emit ctrl_->status_toast(msg, !ok);
}

void ExtensionsPage::on_search_catalog() {
    QUrl url(QString::fromStdString(ctrl_->preferences().catalog_url));
    if (!url.isValid()) {
        catalog_status_lbl_->setText("Invalid Perry-Modules catalog URL in Settings.");
        return;
    }
    catalog_status_lbl_->setText("Fetching catalog from " + url.toString() + " ...");
    QNetworkReply* reply = net_->get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            catalog_status_lbl_->setText(
                QString("Offline or unreachable (%1). Local offline module imports remain active.")
                    .arg(reply->errorString()));
            return;
        }
        try {
            auto j = nlohmann::json::parse(reply->readAll().toStdString());
            nlohmann::json arr = j.is_array() ? j : j.value("modules", nlohmann::json::array());
            populate_catalog(arr);
        } catch (const std::exception& ex) {
            catalog_status_lbl_->setText(QString("Catalog parse error: %1").arg(ex.what()));
        }
    });
}

void ExtensionsPage::populate_catalog(const nlohmann::json& arr) {
    while (QLayoutItem* item = catalog_list_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }
    const QString query = search_edit_->text().trimmed();
    const QString cat = cat_filter_->currentData().toString();
    int shown = 0;

    for (const auto& mj : arr) {
        QString name = QString::fromStdString(mj.value("name", ""));
        QString cat_s = QString::fromStdString(mj.value("category", "other"));
        QString desc = QString::fromStdString(mj.value("description", ""));
        if (cat != "all" && cat_s != cat) continue;
        if (!query.isEmpty() && !name.contains(query, Qt::CaseInsensitive) &&
            !desc.contains(query, Qt::CaseInsensitive)) {
            continue;
        }
        ++shown;
        auto* row = make_sheet("M3SubSheet");
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(12, 10, 12, 10);
        auto* col = new QVBoxLayout();
        auto* t = new QLabel(name + " · v" + QString::fromStdString(mj.value("version", "1.0.0")));
        t->setObjectName("SubHeading");
        auto* d = new QLabel(desc);
        d->setObjectName("Caption");
        d->setWordWrap(true);
        col->addWidget(t);
        col->addWidget(d);

        auto* open_repo = new QPushButton("Open in GitHub");
        open_repo->setObjectName("GhostBtn");
        QString dl_url = QString::fromStdString(
            mj.value("homepage", std::string(perry::sdk::kGithubModulesUrl)));
        connect(open_repo, &QPushButton::clicked, this,
                [dl_url]() { QDesktopServices::openUrl(QUrl(dl_url)); });
        rl->addLayout(col, 1);
        rl->addWidget(open_repo);
        catalog_list_layout_->addWidget(row);
    }
    catalog_status_lbl_->setText(QString("Catalog ready — %1 matching module(s)").arg(shown));
}

// ============================================================================
// AppSettingsPage
// ============================================================================

AppSettingsPage::AppSettingsPage(AppController* controller, QWidget* parent)
    : QWidget(parent), ctrl_(controller) {
    net_ = new QNetworkAccessManager(this);

    menu_split_ = new QBoxLayout(QBoxLayout::LeftToRight, this);
    menu_split_->setContentsMargins(24, 14, 24, 24);
    menu_split_->setSpacing(18);

    // Left Categorized Material 3 Expressive Settings Menu
    nav_menu_card_ = make_sheet("M3Sheet");
    nav_menu_card_->setMinimumWidth(216);
    nav_menu_card_->setMaximumWidth(240);
    nav_menu_layout_ = new QBoxLayout(QBoxLayout::TopToBottom, nav_menu_card_);
    nav_menu_layout_->setContentsMargins(10, 10, 10, 10);
    nav_menu_layout_->setSpacing(4);

    auto* menu_grp = new QButtonGroup(this);
    menu_grp->setExclusive(true);

    struct CatSpec {
        const char* label;
        perry::ui::IconKind icon;
    };
    const std::vector<CatSpec> cats = {
        {"Appearance", perry::ui::IconKind::Palette},
        {"Sources", perry::ui::IconKind::Extensions},
        {"Logs", perry::ui::IconKind::Logs},
        {"Backup", perry::ui::IconKind::Backup},
        {"Updates", perry::ui::IconKind::Update},
    };
    for (int i = 0; i < static_cast<int>(cats.size()); ++i) {
        auto* btn = new QPushButton(QString::fromUtf8(cats[static_cast<std::size_t>(i)].label));
        btn->setObjectName("NavCatBtn");
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setIconSize(QSize(18, 18));
        btn->setMinimumHeight(44);
        btn->setCursor(Qt::PointingHandCursor);
        menu_grp->addButton(btn, i);
        nav_menu_layout_->addWidget(btn);
        cat_buttons_.emplace_back(btn, cats[static_cast<std::size_t>(i)].icon);
        connect(btn, &QPushButton::clicked, this, [this, i]() { select_category(i); });
    }
    nav_menu_layout_->addStretch(1);

    // Right Scrollable Category Stack
    auto* right_scroll = new QScrollArea(this);
    right_scroll->setWidgetResizable(true);
    right_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    cat_stack_ = new QStackedWidget();
    right_scroll->setWidget(cat_stack_);

    menu_split_->addWidget(nav_menu_card_, 0, Qt::AlignTop);
    menu_split_->addWidget(right_scroll, 1);

    auto make_cat_page = [](const QString& title, const QString& subtitle, QVBoxLayout** out_col) {
        auto* w = new QWidget();
        auto* col = new QVBoxLayout(w);
        col->setContentsMargins(0, 2, 4, 24);
        col->setSpacing(10);
        auto* h_lbl = new QLabel(title);
        h_lbl->setObjectName("PageTitle");
        auto* s_lbl = new QLabel(subtitle);
        s_lbl->setObjectName("Caption");
        s_lbl->setWordWrap(true);
        col->addWidget(h_lbl);
        col->addWidget(s_lbl);
        col->addSpacing(6);
        *out_col = col;
        return w;
    };

    // Category 0: Appearance
    QVBoxLayout* app_col = nullptr;
    auto* cat_app = make_cat_page(
        "Appearance",
        "Customize Perry's Material 3 dynamic palette, information density, and motion.",
        &app_col);

    theme_dd_ = new perry::ui::MaterialDropdown();
    for (auto t : perry::ui::all_app_themes()) {
        theme_dd_->addItem(perry::ui::app_theme_label(t),
                           QString::fromUtf8(perry::ui::to_string(t).data()));
    }
    density_dd_ = new perry::ui::MaterialDropdown();
    density_dd_->addItem("Comfortable", "comfortable");
    density_dd_->addItem("Compact", "compact");
    anim_switch_ = new perry::ui::MaterialSwitch();

    QLabel* ic = nullptr;
    app_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Palette, "Color Theme",
        "Material 3 Expressive surface palette applied across every workspace",
        theme_dd_, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Palette);

    app_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Tune, "Layout Density",
        "Choose spacious editorial spacing or compact multi-control density",
        density_dd_, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Tune);

    app_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Lighting, "Expressive Animations",
        "Animate indicator capsules, lighting previews, and transitions",
        anim_switch_, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Lighting);
    app_col->addStretch(1);
    cat_stack_->addWidget(cat_app);

    // Category 1: Sources & Extensions
    QVBoxLayout* src_col = nullptr;
    auto* cat_src = make_cat_page(
        "Sources & Modules",
        "Configure the remote Perry-Modules index endpoint and module discovery conventions.",
        &src_col);

    auto* src_card = make_sheet("M3Sheet");
    auto* srcl = new QVBoxLayout(src_card);
    srcl->setContentsMargins(16, 16, 16, 16);
    srcl->setSpacing(12);
    auto* src_head = new QHBoxLayout();
    src_head->setSpacing(14);
    auto* src_badge = make_sheet("M3DeviceStage");
    src_badge->setFixedSize(38, 38);
    auto* sbl = new QVBoxLayout(src_badge);
    sbl->setContentsMargins(0, 0, 0, 0);
    sbl->setAlignment(Qt::AlignCenter);
    auto* src_icon_lbl = new QLabel(src_badge);
    sbl->addWidget(src_icon_lbl);
    tile_icons_.emplace_back(src_icon_lbl, perry::ui::IconKind::Extensions);
    auto* src_txt = new QVBoxLayout();
    src_txt->setSpacing(2);
    auto* src_t = new QLabel("Catalog Index URL");
    src_t->setObjectName("SubHeading");
    auto* src_s = new QLabel("Remote Perry-Modules index.json endpoint (fetched only on request)");
    src_s->setObjectName("Caption");
    src_s->setWordWrap(true);
    src_txt->addWidget(src_t);
    src_txt->addWidget(src_s);
    src_head->addWidget(src_badge);
    src_head->addLayout(src_txt, 1);
    srcl->addLayout(src_head);

    auto* url_row = new QHBoxLayout();
    url_row->setSpacing(8);
    catalog_url_edit_ = new QLineEdit();
    catalog_url_edit_->setPlaceholderText("Perry-Modules catalog index.json URL");
    auto* save_url_btn = new QPushButton("Save Source");
    save_url_btn->setObjectName("PrimaryBtn");
    save_url_btn->setCursor(Qt::PointingHandCursor);
    auto* reset_url_btn = new QPushButton("Default");
    reset_url_btn->setObjectName("TonalBtn");
    reset_url_btn->setCursor(Qt::PointingHandCursor);
    url_row->addWidget(catalog_url_edit_, 1);
    url_row->addWidget(reset_url_btn);
    url_row->addWidget(save_url_btn);
    srcl->addLayout(url_row);
    src_col->addWidget(src_card);

    src_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Device, "Zero Built-In Device Modules",
        "Perry separates core UI and hardware modules cleanly. Modules follow Perry-Modules/<device-name>/.",
        nullptr, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Device);
    src_col->addStretch(1);
    cat_stack_->addWidget(cat_src);

    // Category 2: Diagnostics & Logs
    QVBoxLayout* log_col = nullptr;
    auto* cat_log = make_cat_page(
        "Diagnostics & Logs",
        "Inspect structured runtime and HID transport logs collected since startup.",
        &log_col);

    auto* log_bar = make_sheet("M3Sheet");
    auto* lbl = new QVBoxLayout(log_bar);
    lbl->setContentsMargins(16, 14, 16, 14);
    lbl->setSpacing(10);
    auto* l_ctrl = new QHBoxLayout();
    l_ctrl->setSpacing(8);
    log_level_dd_ = new perry::ui::MaterialDropdown();
    log_level_dd_->addItem("All Levels", "all");
    log_level_dd_->addItem("Info+", "info");
    log_level_dd_->addItem("Warnings+", "warn");
    log_level_dd_->addItem("Errors Only", "error");
    log_search_edit_ = new QLineEdit();
    log_search_edit_->setPlaceholderText("Filter logs...");
    auto* copy_log_btn = new QPushButton("Copy");
    copy_log_btn->setObjectName("TonalBtn");
    copy_log_btn->setCursor(Qt::PointingHandCursor);
    auto* save_log_btn = new QPushButton("Export .log");
    save_log_btn->setObjectName("PrimaryBtn");
    save_log_btn->setCursor(Qt::PointingHandCursor);
    l_ctrl->addWidget(log_level_dd_);
    l_ctrl->addWidget(log_search_edit_, 1);
    l_ctrl->addWidget(copy_log_btn);
    l_ctrl->addWidget(save_log_btn);
    lbl->addLayout(l_ctrl);

    auto* log_well = make_sheet("M3DeviceStage");
    auto* lwl = new QVBoxLayout(log_well);
    lwl->setContentsMargins(10, 10, 10, 10);
    log_view_ = new QTextEdit();
    log_view_->setReadOnly(true);
    log_view_->setFontFamily("monospace");
    log_view_->setMinimumHeight(320);
    lwl->addWidget(log_view_);
    lbl->addWidget(log_well);
    log_col->addWidget(log_bar, 1);
    cat_stack_->addWidget(cat_log);

    // Category 3: Backup & Restore
    QVBoxLayout* bak_col = nullptr;
    auto* cat_bak = make_cat_page(
        "Backup & Restore",
        "Portable offline snapshots of all downloaded module profiles, palettes, presets, macros, and preferences.",
        &bak_col);

    auto* export_btn = new QPushButton("Export Backup...");
    export_btn->setObjectName("PrimaryBtn");
    export_btn->setCursor(Qt::PointingHandCursor);
    auto* restore_btn = new QPushButton("Restore Backup...");
    restore_btn->setObjectName("TonalBtn");
    restore_btn->setCursor(Qt::PointingHandCursor);

    bak_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Backup, "Export Settings Bundle",
        "Write an offline JSON backup of every module's saved state and Perry preferences",
        export_btn, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Backup);

    bak_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Import, "Restore Settings Bundle",
        "Load a saved Perry JSON archive and restore module profiles immediately",
        restore_btn, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Import);
    bak_col->addStretch(1);
    cat_stack_->addWidget(cat_bak);

    // Category 4: About & Updates
    QVBoxLayout* upd_col = nullptr;
    auto* cat_upd = make_cat_page(
        "About & Updates",
        "Application version details, source repositories, and manual remote update checks.",
        &upd_col);

    auto* upd_btn = new QPushButton("Check Now");
    upd_btn->setObjectName("PrimaryBtn");
    upd_btn->setCursor(Qt::PointingHandCursor);
    upd_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Update,
        QString("Perry v%1").arg(QString::fromUtf8(perry::sdk::kAppVersion.data())),
        QString("SDK ABI %1 · Zero telemetry, offline-first").arg(
            QString::fromUtf8(perry::sdk::kSdkAbiString.data())),
        upd_btn, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Update);

    auto* status_well = make_sheet("M3DeviceStage");
    auto* sw_l = new QHBoxLayout(status_well);
    sw_l->setContentsMargins(16, 12, 16, 12);
    update_status_lbl_ = new QLabel(
        "Ready (offline mode active until Check Now is clicked).");
    update_status_lbl_->setObjectName("Caption");
    update_status_lbl_->setWordWrap(true);
    sw_l->addWidget(update_status_lbl_, 1);
    upd_col->addWidget(status_well);

    auto* gh_core = new QPushButton("Open Repo");
    gh_core->setObjectName("TonalBtn");
    gh_core->setCursor(Qt::PointingHandCursor);
    upd_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Github, "Perry Core (GitHub)",
        QString::fromUtf8(perry::sdk::kGithubCoreUrl.data()),
        gh_core, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Github);

    auto* gh_mods = new QPushButton("Open Repo");
    gh_mods->setObjectName("TonalBtn");
    gh_mods->setCursor(Qt::PointingHandCursor);
    upd_col->addWidget(make_setting_tile(
        perry::ui::IconKind::Extensions, "Perry-Modules (GitHub)",
        QString::fromUtf8(perry::sdk::kGithubModulesUrl.data()),
        gh_mods, &ic));
    tile_icons_.emplace_back(ic, perry::ui::IconKind::Extensions);
    upd_col->addStretch(1);
    cat_stack_->addWidget(cat_upd);

    sync_from_prefs();
    refresh_logs();
    refresh_theme_icons();
    update_menu_layout();

    log_sub_id_ = perry::sdk::LogStore::instance().subscribe([this](const perry::sdk::LogEntry&) {
        QMetaObject::invokeMethod(this, &AppSettingsPage::refresh_logs, Qt::QueuedConnection);
    });

    auto push_prefs = [this]() {
        auto p = ctrl_->preferences();
        p.theme = theme_dd_->currentData().toString().toStdString();
        p.density = density_dd_->currentData().toString().toStdString();
        p.animations = anim_switch_->isChecked();
        p.catalog_url = catalog_url_edit_->text().trimmed().toStdString();
        ctrl_->update_preferences(p);
    };
    connect(theme_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [push_prefs](int) {
        push_prefs();
    });
    connect(density_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this, [push_prefs](int) {
        push_prefs();
    });
    connect(anim_switch_, &QAbstractButton::toggled, this, [push_prefs](bool) { push_prefs(); });
    connect(save_url_btn, &QPushButton::clicked, this, push_prefs);
    connect(reset_url_btn, &QPushButton::clicked, this, [this, push_prefs]() {
        catalog_url_edit_->setText(QString::fromUtf8(perry::sdk::kDefaultCatalogUrl.data()));
        push_prefs();
    });
    connect(ctrl_, &AppController::preferences_changed, this,
            [this](const perry::sdk::AppPreferences&) { refresh_theme_icons(); });

    connect(log_level_dd_, &perry::ui::MaterialDropdown::currentIndexChanged, this,
            [this](int) { refresh_logs(); });
    connect(log_search_edit_, &QLineEdit::textChanged, this, [this](const QString&) { refresh_logs(); });
    connect(copy_log_btn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(log_view_->toPlainText());
        emit ctrl_->status_toast("Copied startup logs to clipboard", false);
    });
    connect(save_log_btn, &QPushButton::clicked, this, [this]() {
        QString path = QFileDialog::getSaveFileName(this, "Save Perry Startup Log",
                                                    "perry-startup.log", "Log Files (*.log *.txt)");
        if (path.isEmpty()) return;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            f.write(log_view_->toPlainText().toUtf8());
            emit ctrl_->status_toast("Saved logs to " + path, false);
        }
    });

    connect(export_btn, &QPushButton::clicked, this, &AppSettingsPage::on_export_backup);
    connect(restore_btn, &QPushButton::clicked, this, &AppSettingsPage::on_restore_backup);
    connect(gh_core, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromUtf8(perry::sdk::kGithubCoreUrl.data())));
    });
    connect(gh_mods, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromUtf8(perry::sdk::kGithubModulesUrl.data())));
    });
    connect(upd_btn, &QPushButton::clicked, this, &AppSettingsPage::on_check_updates);
}

AppSettingsPage::~AppSettingsPage() {
    if (log_sub_id_ > 0) {
        perry::sdk::LogStore::instance().unsubscribe(log_sub_id_);
        log_sub_id_ = -1;
    }
}

void AppSettingsPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    update_menu_layout();
}

void AppSettingsPage::select_category(int index) {
    if (!cat_stack_ || index < 0 || index >= cat_stack_->count()) return;
    cat_stack_->setCurrentIndex(index);
    for (int i = 0; i < static_cast<int>(cat_buttons_.size()); ++i) {
        cat_buttons_[static_cast<std::size_t>(i)].first->setChecked(i == index);
    }
    refresh_theme_icons();
}

void AppSettingsPage::update_menu_layout() {
    if (!menu_split_ || !nav_menu_card_ || !nav_menu_layout_) return;
    const bool narrow = width() < 740;
    menu_split_->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    nav_menu_layout_->setDirection(narrow ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    if (narrow) {
        nav_menu_card_->setMinimumWidth(0);
        nav_menu_card_->setMaximumWidth(16777215);
    } else {
        nav_menu_card_->setMinimumWidth(204);
        nav_menu_card_->setMaximumWidth(232);
    }
    for (const auto& [btn, _] : cat_buttons_) {
        btn->setSizePolicy(narrow ? QSizePolicy::Expanding : QSizePolicy::Preferred,
                           QSizePolicy::Fixed);
    }
}

void AppSettingsPage::refresh_theme_icons() {
    const auto& pal = perry::ui::current_dynamic_palette();
    for (const auto& [btn, kind] : cat_buttons_) {
        const QColor fg = btn->isChecked() ? pal.on_primary_container : pal.text_muted;
        btn->setIcon(perry::ui::make_icon(kind, fg, 18));
    }
    for (const auto& [lbl, kind] : tile_icons_) {
        if (lbl) lbl->setPixmap(perry::ui::make_icon(kind, pal.primary, 18).pixmap(18, 18));
    }
}

void AppSettingsPage::sync_from_prefs() {
    const auto& p = ctrl_->preferences();
    for (int i = 0; i < theme_dd_->count(); ++i) {
        if (theme_dd_->itemData(i).toString().toStdString() == p.theme) {
            theme_dd_->blockSignals(true);
            theme_dd_->setCurrentIndex(i);
            theme_dd_->blockSignals(false);
            break;
        }
    }
    for (int i = 0; i < density_dd_->count(); ++i) {
        if (density_dd_->itemData(i).toString().toStdString() == p.density) {
            density_dd_->blockSignals(true);
            density_dd_->setCurrentIndex(i);
            density_dd_->blockSignals(false);
            break;
        }
    }
    anim_switch_->blockSignals(true);
    anim_switch_->setChecked(p.animations);
    anim_switch_->blockSignals(false);
    catalog_url_edit_->setText(QString::fromStdString(p.catalog_url));
}

void AppSettingsPage::refresh_logs() {
    std::optional<perry::sdk::LogLevel> min_lvl;
    QString lvl_s = log_level_dd_->currentData().toString();
    if (lvl_s == "info") min_lvl = perry::sdk::LogLevel::Info;
    else if (lvl_s == "warn") min_lvl = perry::sdk::LogLevel::Warning;
    else if (lvl_s == "error") min_lvl = perry::sdk::LogLevel::Error;

    std::string text = perry::sdk::LogStore::instance().format_all(
        min_lvl, log_search_edit_->text().trimmed().toStdString());
    log_view_->setPlainText(QString::fromStdString(text));
}

void AppSettingsPage::on_export_backup() {
    QString path = QFileDialog::getSaveFileName(this, "Export Perry Settings Backup",
                                                "perry-settings-backup.json", "JSON (*.json)");
    if (path.isEmpty()) return;
    QString msg;
    bool ok = ctrl_->export_backup(path.toStdString(), msg);
    emit ctrl_->status_toast(msg, !ok);
}

void AppSettingsPage::on_restore_backup() {
    QString path = QFileDialog::getOpenFileName(this, "Restore Perry Settings Backup",
                                                "", "JSON (*.json)");
    if (path.isEmpty()) return;
    QString msg;
    bool ok = ctrl_->restore_backup(path.toStdString(), msg);
    sync_from_prefs();
    emit ctrl_->status_toast(msg, !ok);
}

void AppSettingsPage::on_check_updates() {
    QUrl url(QString::fromStdString(ctrl_->preferences().catalog_url));
    if (!url.isValid()) url = QUrl(QString::fromUtf8(perry::sdk::kDefaultCatalogUrl.data()));
    update_status_lbl_->setText("Checking remote Perry-Modules update index...");
    QNetworkReply* reply = net_->get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            update_status_lbl_->setText(
                QString("Update check offline or unavailable: %1").arg(reply->errorString()));
            return;
        }
        try {
            auto j = nlohmann::json::parse(reply->readAll().toStdString());
            nlohmann::json arr = j.is_array() ? j : j.value("modules", nlohmann::json::array());
            const auto& installed = ctrl_->registry().modules();
            int updates = 0;
            QStringList names;
            for (const auto& rec : installed) {
                for (const auto& remote : arr) {
                    if (remote.value("id", "") == rec.manifest.id) {
                        std::string rv = remote.value("version", rec.manifest.version);
                        if (rv != rec.manifest.version) {
                            ++updates;
                            names << QString("%1 (%2 -> %3)")
                                         .arg(QString::fromStdString(rec.manifest.name),
                                              QString::fromStdString(rec.manifest.version),
                                              QString::fromStdString(rv));
                        }
                    }
                }
            }
            if (updates > 0) {
                update_status_lbl_->setText(
                    QString("Update(s) available: %1").arg(names.join(", ")));
            } else {
                update_status_lbl_->setText(
                    QString("Up to date · Perry v%1 (%2 installed module(s) checked against %3 remote entry/entries).")
                        .arg(QString::fromUtf8(perry::sdk::kAppVersion.data()))
                        .arg(installed.size())
                        .arg(arr.size()));
            }
        } catch (const std::exception& ex) {
            update_status_lbl_->setText(
                QString("Fetched index, parse warning: %1").arg(ex.what()));
        }
    });
}

}  // namespace perry::app
