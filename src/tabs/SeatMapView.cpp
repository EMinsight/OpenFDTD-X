// SeatMapView.cpp — 客席の格子の値の図
#include "SeatMapView.h"

#include "../core/PaSystem.h"

#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>
#include <algorithm>

namespace ofd {

SeatMapView::SeatMapView(QWidget *parent) : QWidget(parent) { setMinimumSize(420, 220); }

void SeatMapView::set(double length, double width, const std::vector<Mark> &cells, const std::vector<Mark> &marks,
                      double low, double high)
{
    m_l = length; m_w = width; m_cells = cells; m_marks = marks; m_low = low; m_high = high;
    update();
}

QRectF SeatMapView::plan() const
{
    const double k = std::min((width() - 80.0) / m_l, (height() - 24.0) / m_w);
    return QRectF(8, 12, k * m_l, k * m_w);
}

QColor SeatMapView::colour(double v) const
{
    const double g = std::min(std::max((v - m_low) / (m_high - m_low), 0.0), 1.0);
    return QColor(int(220 - g * 180), int(60 + g * 150), 40);
}

QRectF SeatMapView::cell(const Mark &c) const
{
    const QRectF r = plan();
    const double w = r.width() * 0.85 / pa::kRows, h = r.height() * 0.84 / pa::kColumns;
    return QRectF(r.left() + c.x * r.width() - w / 2, r.bottom() - c.y * r.height() - h / 2, w - 1, h - 1);
}

void SeatMapView::paintEvent(QPaintEvent *)
{
    if (m_cells.empty() || !(m_l > 0.0 && m_w > 0.0)) return;
    QPainter p(this);
    QFont f = p.font();
    f.setPointSizeF(8.0);
    p.setFont(f);
    const QRectF r = plan();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(QPalette::Mid), 1));
    p.setBrush(palette().base());
    p.drawRect(r);
    for (const Mark &c : m_cells) p.fillRect(cell(c), colour(c.v));
    for (const Mark &c : m_marks) {
        const QPointF at(r.left() + c.x * r.width(), r.bottom() - c.y * r.height());
        p.setPen(c.source ? QPen(palette().color(QPalette::Text), 1) : QPen(Qt::white, 1.5));
        p.setBrush(c.source ? QBrush(palette().color(QPalette::Text)) : QBrush(Qt::NoBrush));
        p.drawEllipse(at, c.source ? 3 : 4, c.source ? 3 : 4);
        p.drawText(at + (c.source ? QPointF(-4, -8) : QPointF(6, 4)), c.name);
    }
    const QRectF bar(r.right() + 16, r.top(), 10, r.height());
    QLinearGradient g(bar.bottomLeft(), bar.topLeft());
    for (int i = 0; i <= 4; ++i) g.setColorAt(i / 4.0, colour(m_low + (m_high - m_low) * i / 4.0));
    p.fillRect(bar, g);
    p.setPen(palette().color(QPalette::Text));
    p.drawText(bar.topRight() + QPointF(4, 9), QString::number(m_high, 'f', 2));
    p.drawText(bar.bottomRight() + QPointF(4, 0), QString::number(m_low, 'f', 2));
}

bool SeatMapView::event(QEvent *e)
{
    if (e->type() != QEvent::ToolTip) return QWidget::event(e);
    const auto *h = static_cast<QHelpEvent *>(e);
    for (const Mark &c : m_cells) {
        if (!cell(c).contains(h->pos())) continue;
        QToolTip::showText(h->globalPos(), QStringLiteral("x %1 m, y %2 m: %3%4")
            .arg(c.x * m_l, 0, 'f', 1).arg(c.y * m_w, 0, 'f', 1).arg(c.v, 0, 'f', 2).arg(m_unit), this);
        return true;
    }
    QToolTip::hideText();
    return true;
}

} // namespace ofd
