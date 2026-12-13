#include "icons.hpp"

#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace phantom_air::gui {

namespace {

const char* icon_asset_path(IconKind kind) {
    switch (kind) {
        case IconKind::Mouse: return ":/assets/icons/mouse.svg";
        case IconKind::Lighting: return ":/assets/icons/sun.svg";
        case IconKind::Dpi: return ":/assets/icons/gauge.svg";
        case IconKind::Macro: return ":/assets/icons/zap.svg";
        case IconKind::Device: return ":/assets/icons/cpu.svg";
        case IconKind::Apply: return ":/assets/icons/check.svg";
        case IconKind::Preview: return ":/assets/icons/eye.svg";
        case IconKind::Sync: return ":/assets/icons/refresh-cw.svg";
        case IconKind::DryRun: return ":/assets/icons/sliders-horizontal.svg";
        case IconKind::Record: return ":/assets/icons/record.svg";
        case IconKind::Reset: return ":/assets/icons/rotate-ccw.svg";
        case IconKind::Add: return ":/assets/icons/plus.svg";
        case IconKind::Delete: return ":/assets/icons/trash.svg";
        case IconKind::Palette: return ":/assets/icons/palette.svg";
        case IconKind::Tune: return ":/assets/icons/sliders-horizontal.svg";
        case IconKind::ChevronDown: return ":/assets/icons/chevron-down.svg";
        case IconKind::ChevronLeft: return ":/assets/icons/chevron-left.svg";
        case IconKind::ChevronRight: return ":/assets/icons/chevron-right.svg";
        case IconKind::ArrowLeftRight: return ":/assets/icons/arrow-left-right.svg";
        case IconKind::Repeat: return ":/assets/icons/repeat.svg";
        case IconKind::Sparkles: return ":/assets/icons/sparkles.svg";
        case IconKind::Click: return ":/assets/icons/mouse-pointer-click.svg";
        case IconKind::Wired: return ":/assets/icons/usb.svg";
        case IconKind::Wireless: return ":/assets/icons/wifi.svg";
        case IconKind::PresetDesktop: return ":/assets/icons/monitor.svg";
        case IconKind::PresetFps: return ":/assets/icons/target.svg";
        case IconKind::PresetMoba: return ":/assets/icons/shield.svg";
        case IconKind::PresetWork: return ":/assets/icons/briefcase.svg";
        case IconKind::PresetHighDpi: return ":/assets/icons/zap.svg";
        case IconKind::PresetBaseline: return ":/assets/icons/rotate-ccw.svg";
    }
    return ":/assets/icons/mouse.svg";
}

}  // namespace

QIcon make_icon(IconKind kind, const QColor& color, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);

    QSvgRenderer renderer(QString::fromLatin1(icon_asset_path(kind)));
    if (renderer.isValid()) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&p, QRectF(0.0, 0.0, size * 2.0, size * 2.0));
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(pm.rect(), color);
    }

    QIcon icon;
    icon.addPixmap(pm);
    return icon;
}

}  // namespace phantom_air::gui
