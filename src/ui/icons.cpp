#include "perry_ui/icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace perry::ui {

namespace {

/// Google Material Symbols / Material Icons Rounded (24x24 grid) vector paths.
void draw_svg_filled(QPainter& p, const char* svg_d, const QColor& color) {
    // Minimal fast path decoder supporting M/L/H/V/C/Q/Z for Material 24x24 glyphs
    QPainterPath path;
    const QString d = QString::fromLatin1(svg_d);
    const int n = d.size();
    int i = 0;

    auto skip = [&]() {
        while (i < n && (d[i].isSpace() || d[i] == ',')) ++i;
    };
    auto has_num = [&]() -> bool {
        skip();
        if (i >= n) return false;
        QChar c = d[i];
        return c.isDigit() || c == '-' || c == '+' || c == '.';
    };
    auto next_num = [&]() -> double {
        skip();
        int st = i;
        if (i < n && (d[i] == '-' || d[i] == '+')) ++i;
        while (i < n && d[i].isDigit()) ++i;
        if (i < n && d[i] == '.') {
            ++i;
            while (i < n && d[i].isDigit()) ++i;
        }
        return QStringView(d).mid(st, i - st).toDouble();
    };

    char cmd = 'M';
    double cx = 0.0, cy = 0.0;
    while (i < n) {
        skip();
        if (i >= n) break;
        if (d[i].isLetter()) {
            cmd = d[i].toLatin1();
            ++i;
            if (cmd == 'Z' || cmd == 'z') {
                path.closeSubpath();
                continue;
            }
        }
        if (!has_num()) {
            ++i;
            continue;
        }
        switch (cmd) {
            case 'M':
                cx = next_num();
                cy = next_num();
                path.moveTo(cx, cy);
                cmd = 'L';
                break;
            case 'm': {
                double dx = next_num(), dy = next_num();
                cx += dx;
                cy += dy;
                path.moveTo(cx, cy);
                cmd = 'l';
                break;
            }
            case 'L':
                cx = next_num();
                cy = next_num();
                path.lineTo(cx, cy);
                break;
            case 'l':
                cx += next_num();
                cy += next_num();
                path.lineTo(cx, cy);
                break;
            case 'H':
                cx = next_num();
                path.lineTo(cx, cy);
                break;
            case 'h':
                cx += next_num();
                path.lineTo(cx, cy);
                break;
            case 'V':
                cy = next_num();
                path.lineTo(cx, cy);
                break;
            case 'v':
                cy += next_num();
                path.lineTo(cx, cy);
                break;
            case 'C': {
                double x1 = next_num(), y1 = next_num();
                double x2 = next_num(), y2 = next_num();
                cx = next_num();
                cy = next_num();
                path.cubicTo(x1, y1, x2, y2, cx, cy);
                break;
            }
            case 'c': {
                double x1 = cx + next_num(), y1 = cy + next_num();
                double x2 = cx + next_num(), y2 = cy + next_num();
                cx += next_num();
                cy += next_num();
                path.cubicTo(x1, y1, x2, y2, cx, cy);
                break;
            }
            case 'Q': {
                double x1 = next_num(), y1 = next_num();
                cx = next_num();
                cy = next_num();
                path.quadTo(x1, y1, cx, cy);
                break;
            }
            default:
                ++i;
                break;
        }
    }
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPath(path);
}

}  // namespace

QIcon make_icon(IconKind kind, const QColor& color, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(size / 24.0, size / 24.0);

    // Default Material Symbols rounded stroke style (1.9dp stroke) for technical/geometric icons,
    // plus canonical filled/rounded Material paths for signature navigation & status icons.
    QPen pen(color, 1.95, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (kind) {
        case IconKind::Home: {
            // Material Symbols Rounded Home (filled silhouette)
            draw_svg_filled(
                p,
                "M5 20 Q4 20 4 19 V10.5 Q4 9.7 4.6 9.2 L11.1 4.2 Q12 3.5 12.9 4.2 L19.4 9.2 Q20 9.7 20 10.5 V19 Q20 20 19 20 H14.5 Q14 20 14 19.5 V14 Q14 13.5 13.5 13.5 H10.5 Q10 13.5 10 14 V19.5 Q10 20 9.5 20 Z",
                color);
            break;
        }
        case IconKind::Extensions: {
            // Material Symbols Rounded Widgets / Extension Blocks
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(3.5, 3.5, 7.5, 7.5), 2.0, 2.0);
            p.drawRoundedRect(QRectF(13.0, 3.5, 7.5, 7.5), 2.0, 2.0);
            p.drawRoundedRect(QRectF(3.5, 13.0, 7.5, 7.5), 2.0, 2.0);
            p.save();
            p.translate(16.75, 16.75);
            p.rotate(45.0);
            p.drawRoundedRect(QRectF(-3.6, -3.6, 7.2, 7.2), 1.6, 1.6);
            p.restore();
            break;
        }
        case IconKind::Settings: {
            // Material Symbols Rounded Settings Gear
            draw_svg_filled(
                p,
                "M10.1 21 Q9.5 21 9.1 20.6 L8.6 18.6 Q7.8 18.2 7.2 17.7 L5.2 18.3 Q4.6 18.5 4.2 18 L2.9 15.8 Q2.6 15.2 3.1 14.7 L4.6 13.3 Q4.5 12.6 4.5 12 Q4.5 11.4 4.6 10.7 L3.1 9.3 Q2.6 8.8 2.9 8.2 L4.2 6 Q4.6 5.5 5.2 5.7 L7.2 6.3 Q7.8 5.8 8.6 5.4 L9.1 3.4 Q9.5 3 10.1 3 H13.9 Q14.5 3 14.9 3.4 L15.4 5.4 Q16.2 5.8 16.8 6.3 L18.8 5.7 Q19.4 5.5 19.8 6 L21.1 8.2 Q21.4 8.8 20.9 9.3 L19.4 10.7 Q19.5 11.4 19.5 12 Q19.5 12.6 19.4 13.3 L20.9 14.7 Q21.4 15.2 21.1 15.8 L19.8 18 Q19.4 18.5 18.8 18.3 L16.8 17.7 Q16.2 18.2 15.4 18.6 L14.9 20.6 Q14.5 21 13.9 21 Z",
                color);
            p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::transparent);
            p.drawEllipse(QPointF(12, 12), 3.4, 3.4);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            break;
        }
        case IconKind::Tune: {
            // Material Tune Sliders
            p.drawLine(3.5, 6.5, 20.5, 6.5);
            p.drawLine(3.5, 12.0, 20.5, 12.0);
            p.drawLine(3.5, 17.5, 20.5, 17.5);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(7.5, 4.0, 3.0, 5.0), 1.5, 1.5);
            p.drawRoundedRect(QRectF(14.0, 9.5, 3.0, 5.0), 1.5, 1.5);
            p.drawRoundedRect(QRectF(8.5, 15.0, 3.0, 5.0), 1.5, 1.5);
            break;
        }
        case IconKind::Mouse:
        case IconKind::Controls: {
            // Material Rounded Mouse
            p.drawRoundedRect(QRectF(6.8, 3.0, 10.4, 18.0), 5.2, 5.2);
            p.drawLine(12.0, 3.2, 12.0, 9.6);
            p.drawLine(7.0, 9.6, 17.0, 9.6);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(11.0, 5.2, 2.0, 3.2), 1.0, 1.0);
            break;
        }
        case IconKind::Keyboard: {
            p.drawRoundedRect(QRectF(2.8, 5.5, 18.4, 13.0), 2.6, 2.6);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            for (double y : {8.8, 11.8}) {
                for (double x = 5.4; x <= 17.6; x += 2.6) {
                    p.drawRoundedRect(QRectF(x, y, 1.8, 1.8), 0.5, 0.5);
                }
            }
            p.drawRoundedRect(QRectF(7.2, 14.8, 9.6, 1.8), 0.9, 0.9);
            break;
        }
        case IconKind::Gamepad: {
            // Material SportsEsports
            p.drawRoundedRect(QRectF(2.8, 6.2, 18.4, 11.6), 5.5, 5.5);
            p.drawLine(6.4, 12.0, 10.0, 12.0);
            p.drawLine(8.2, 10.2, 8.2, 13.8);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(15.2, 10.6), 1.25, 1.25);
            p.drawEllipse(QPointF(17.4, 13.2), 1.25, 1.25);
            break;
        }
        case IconKind::Headset: {
            // Material Headphones
            p.drawArc(QRectF(4.5, 4.0, 15.0, 15.0), 0, 180 * 16);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(3.8, 12.0, 3.8, 7.2), 1.8, 1.8);
            p.drawRoundedRect(QRectF(16.4, 12.0, 3.8, 7.2), 1.8, 1.8);
            break;
        }
        case IconKind::Peripheral:
        case IconKind::Device: {
            // Material Devices / Memory Chip
            p.drawRoundedRect(QRectF(5.5, 5.5, 13.0, 13.0), 2.4, 2.4);
            p.drawRoundedRect(QRectF(9.0, 9.0, 6.0, 6.0), 1.0, 1.0);
            for (double d : {9.0, 12.0, 15.0}) {
                p.drawLine(d, 3.0, d, 5.2);
                p.drawLine(d, 18.8, d, 21.0);
                p.drawLine(3.0, d, 5.2, d);
                p.drawLine(18.8, d, 21.0, d);
            }
            break;
        }
        case IconKind::Lighting:
        case IconKind::Palette: {
            // Material LightMode / Brightness
            p.setBrush(color);
            p.drawEllipse(QPointF(12.0, 12.0), 4.2, 4.2);
            for (int a = 0; a < 360; a += 45) {
                p.save();
                p.translate(12.0, 12.0);
                p.rotate(a);
                p.drawLine(0.0, -7.2, 0.0, -9.2);
                p.restore();
            }
            break;
        }
        case IconKind::Performance: {
            // Material Speed Gauge
            p.drawArc(QRectF(3.5, 4.5, 17.0, 17.0), -25 * 16, 230 * 16);
            p.drawLine(12.0, 13.5, 16.8, 8.2);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(12.0, 13.5), 2.0, 2.0);
            break;
        }
        case IconKind::Macro: {
            // Material Bolt / Quick Action
            draw_svg_filled(
                p,
                "M11 21 Q10.2 21 10.4 20.1 L11.5 14 H7.4 Q6.6 14 7.1 13.1 L13.1 3.5 Q13.7 2.8 14.3 3.2 Q14.8 3.6 14.6 4.4 L13.5 10 H17.5 Q18.4 10 17.8 10.9 L11.8 20.5 Q11.4 21 11 21 Z",
                color);
            break;
        }
        case IconKind::Apply:
        case IconKind::Check: {
            p.setPen(QPen(color, 2.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(5.0, 12.5, 9.8, 17.2);
            p.drawLine(9.8, 17.2, 19.2, 7.2);
            break;
        }
        case IconKind::Sync:
        case IconKind::Update:
        case IconKind::Repeat: {
            p.drawArc(QRectF(4.8, 4.8, 14.4, 14.4), 35 * 16, 285 * 16);
            p.drawLine(15.2, 4.5, 19.2, 5.2);
            p.drawLine(19.2, 5.2, 18.6, 9.2);
            break;
        }
        case IconKind::DryRun:
        case IconKind::Logs: {
            // Material Article / Terminal Logs
            p.drawRoundedRect(QRectF(4.5, 3.5, 15.0, 17.0), 2.4, 2.4);
            p.drawLine(8.0, 8.5, 16.0, 8.5);
            p.drawLine(8.0, 12.2, 16.0, 12.2);
            p.drawLine(8.0, 15.9, 13.2, 15.9);
            break;
        }
        case IconKind::Record: {
            p.drawEllipse(QPointF(12.0, 12.0), 7.5, 7.5);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(12.0, 12.0), 3.6, 3.6);
            break;
        }
        case IconKind::Reset: {
            p.drawArc(QRectF(4.8, 4.8, 14.4, 14.4), 40 * 16, 265 * 16);
            p.drawLine(6.8, 4.6, 4.8, 8.6);
            p.drawLine(4.8, 8.6, 9.2, 9.4);
            break;
        }
        case IconKind::Add: {
            p.setPen(QPen(color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(12.0, 5.0, 12.0, 19.0);
            p.drawLine(5.0, 12.0, 19.0, 12.0);
            break;
        }
        case IconKind::Delete: {
            p.drawLine(5.5, 7.0, 18.5, 7.0);
            p.drawLine(9.5, 4.4, 14.5, 4.4);
            p.drawRoundedRect(QRectF(7.2, 7.0, 9.6, 13.0), 2.0, 2.0);
            p.drawLine(10.2, 10.2, 10.2, 16.5);
            p.drawLine(13.8, 10.2, 13.8, 16.5);
            break;
        }
        case IconKind::Duplicate: {
            p.drawRoundedRect(QRectF(8.0, 8.0, 11.2, 11.2), 2.2, 2.2);
            p.drawLine(5.0, 15.2, 5.0, 5.0);
            p.drawLine(5.0, 5.0, 15.2, 5.0);
            break;
        }
        case IconKind::Import: {
            p.drawLine(12.0, 4.0, 12.0, 14.8);
            p.drawLine(8.2, 11.2, 12.0, 15.0);
            p.drawLine(15.8, 11.2, 12.0, 15.0);
            p.drawLine(5.0, 19.2, 19.0, 19.2);
            break;
        }
        case IconKind::Export:
        case IconKind::Backup: {
            p.drawLine(12.0, 15.0, 12.0, 4.2);
            p.drawLine(8.2, 7.8, 12.0, 4.0);
            p.drawLine(15.8, 7.8, 12.0, 4.0);
            p.drawLine(5.0, 19.2, 19.0, 19.2);
            break;
        }
        case IconKind::Github: {
            // Material Public / Code Repo Circle
            p.drawEllipse(QPointF(12.0, 12.0), 8.2, 8.2);
            p.drawLine(8.2, 9.2, 5.8, 12.0);
            p.drawLine(5.8, 12.0, 8.2, 14.8);
            p.drawLine(15.8, 9.2, 18.2, 12.0);
            p.drawLine(18.2, 12.0, 15.8, 14.8);
            p.drawLine(13.2, 8.2, 10.8, 15.8);
            break;
        }
        case IconKind::ChevronDown:
            p.drawLine(6.2, 9.0, 12.0, 14.8);
            p.drawLine(12.0, 14.8, 17.8, 9.0);
            break;
        case IconKind::ChevronLeft:
            p.drawLine(14.8, 6.2, 9.0, 12.0);
            p.drawLine(9.0, 12.0, 14.8, 17.8);
            break;
        case IconKind::ChevronRight:
            p.drawLine(9.2, 6.2, 15.0, 12.0);
            p.drawLine(15.0, 12.0, 9.2, 17.8);
            break;
        case IconKind::ArrowLeft:
            p.drawLine(19.0, 12.0, 5.2, 12.0);
            p.drawLine(11.0, 6.2, 5.2, 12.0);
            p.drawLine(11.0, 17.8, 5.2, 12.0);
            break;
        case IconKind::Wired: {
            p.drawLine(3.8, 12.0, 14.5, 12.0);
            p.drawRoundedRect(QRectF(14.5, 8.8, 5.5, 6.4), 1.6, 1.6);
            break;
        }
        case IconKind::Wireless: {
            p.drawArc(QRectF(4.8, 6.8, 14.4, 14.4), 35 * 16, 110 * 16);
            p.drawArc(QRectF(8.0, 10.0, 8.0, 8.0), 35 * 16, 110 * 16);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(12.0, 16.8), 1.6, 1.6);
            break;
        }
        case IconKind::Battery: {
            p.drawRoundedRect(QRectF(3.5, 7.8, 14.8, 8.4), 2.0, 2.0);
            p.drawLine(19.8, 10.4, 19.8, 13.6);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRoundedRect(QRectF(5.5, 9.6, 8.2, 4.8), 1.0, 1.0);
            break;
        }
        case IconKind::Offline: {
            p.drawEllipse(QPointF(12.0, 12.0), 7.6, 7.6);
            p.drawLine(7.0, 17.0, 17.0, 7.0);
            break;
        }
    }

    return QIcon(pm);
}

}  // namespace perry::ui
