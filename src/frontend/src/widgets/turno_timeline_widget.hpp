#pragma once

/**
 * @file turno_timeline_widget.hpp
 * @brief Línea de tiempo vertical de un turno: franjas, eventos y margen.
 *
 * Consume el `TurnoVisual::Estado` puro y lo pinta con la paleta de
 * `ScheduleTheme`. Los errores se marcan en rojo y los avisos en ámbar; el
 * detalle de cada bloque aparece en el tooltip.
 */

#include <QColor>
#include <QFont>
#include <QHelpEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRectF>
#include <QSizePolicy>
#include <QToolTip>
#include <QWidget>

#include "dialogs/schedule_theme.hpp"
#include "services/turno_visual.hpp"

class TurnoTimelineWidget : public QWidget
{
public:
    explicit TurnoTimelineWidget(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setEstado(const TurnoVisual::Estado& estado)
    {
        m_estado = estado;
        setMinimumHeight(sizeHint().height());
        updateGeometry();
        update();
    }

    const TurnoVisual::Estado& estado() const { return m_estado; }

    QSize sizeHint() const override
    {
        const int filas = qMax(1, m_estado.bloques.size());
        return QSize(380, kTop + filas * (kRowH + kGap) + kBottom);
    }

    QSize minimumSizeHint() const override { return QSize(260, 80); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const ScheduleTheme::Palette pal = ScheduleTheme::current();
        p.fillRect(rect(), QColor(pal.surface));

        if (m_estado.bloques.isEmpty()) {
            p.setPen(QColor(pal.textMuted));
            p.setFont(QFont(QStringLiteral("Segoe UI"), 10));
            p.drawText(rect(), Qt::AlignCenter,
                       QStringLiteral("Sin franjas ni eventos"));
            return;
        }

        const int anchoBloque = qMax(80, width() - kTimeW - 12);
        for (int i = 0; i < m_estado.bloques.size(); ++i) {
            const int y = kTop + i * (kRowH + kGap);
            if (y + kRowH > height())
                break;

            dibujarBloque(p, pal, m_estado.bloques[i], y, anchoBloque);
        }
    }

    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::ToolTip) {
            auto* ayuda = static_cast<QHelpEvent*>(e);
            const int indice = bloqueEn(ayuda->pos().y());
            if (indice < 0 || indice >= m_estado.bloques.size()) {
                QToolTip::hideText();
                return true;
            }

            const TurnoVisual::Bloque& b = m_estado.bloques[indice];
            QString texto = b.etiqueta;
            if (!b.detalle.isEmpty())
                texto += QLatin1Char('\n') + b.detalle;

            for (const TurnoVisual::Problema& problema : m_estado.problemas) {
                if (problema.indiceEvento >= 0
                    && problema.indiceEvento == b.indiceEvento) {
                    texto += QStringLiteral("\n• ") + problema.mensaje;
                }
            }
            QToolTip::showText(ayuda->globalPos(), texto, this);
            return true;
        }
        return QWidget::event(e);
    }

private:
    int bloqueEn(int y) const
    {
        if (y < kTop)
            return -1;
        const int indice = (y - kTop) / (kRowH + kGap);
        const int dentro = (y - kTop) % (kRowH + kGap);
        if (indice < 0 || indice >= m_estado.bloques.size() || dentro > kRowH)
            return -1;
        return indice;
    }

    static void dibujarBloque(QPainter& p, const ScheduleTheme::Palette& pal,
                              const TurnoVisual::Bloque& bloque, int y,
                              int ancho)
    {
        const QRectF fila(kTimeW, y, ancho, kRowH);

        QColor acento;
        QColor fondo;
        QColor borde;
        QColor texto = QColor(pal.text);
        QColor textoSecundario = QColor(pal.textMuted);

        switch (bloque.tipo) {
        case TurnoVisual::TipoBloque::Franja:
            acento = QColor(pal.accent);
            fondo = QColor(acento.red(), acento.green(), acento.blue(), 28);
            borde = QColor(pal.accent);
            break;
        case TurnoVisual::TipoBloque::Evento:
            acento = QColor(pal.warning);
            fondo = QColor(acento.red(), acento.green(), acento.blue(), 42);
            borde = QColor(pal.warning);
            break;
        case TurnoVisual::TipoBloque::Margen:
            acento = QColor(pal.textSubtle);
            fondo = QColor(pal.surface2);
            borde = QColor(pal.borderStrong);
            texto = QColor(pal.textMuted);
            textoSecundario = QColor(pal.textSubtle);
            break;
        }

        Qt::PenStyle estilo = Qt::SolidLine;
        int grosor = 1;
        if (bloque.severidad == TurnoVisual::Severidad::Error) {
            acento = QColor(pal.danger);
            fondo = QColor(acento.red(), acento.green(), acento.blue(), 42);
            borde = acento;
            grosor = 2;
        } else if (bloque.severidad == TurnoVisual::Severidad::Aviso) {
            borde = QColor(pal.warning);
            grosor = 2;
        }
        if (bloque.tipo == TurnoVisual::TipoBloque::Margen)
            estilo = Qt::DashLine;

        // Hora de inicio a la izquierda.
        p.setPen(QColor(pal.textMuted));
        p.setFont(QFont(QStringLiteral("Segoe UI"), 9, QFont::DemiBold));
        const QString hora = bloque.inicio.isValid()
                                 ? bloque.inicio.toString(QStringLiteral("HH:mm"))
                                 : QStringLiteral("—");
        p.drawText(QRectF(0, y, kTimeW - 10, kRowH),
                   Qt::AlignRight | Qt::AlignVCenter, hora);

        // Bloque.
        p.setPen(QPen(borde, grosor, estilo));
        p.setBrush(fondo);
        p.drawRoundedRect(fila, 8, 8);

        p.setPen(texto);
        p.setFont(QFont(QStringLiteral("Segoe UI"), 10, QFont::DemiBold));
        p.drawText(fila.adjusted(12, 5, -30, -kRowH / 2),
                   Qt::AlignLeft | Qt::AlignVCenter, bloque.etiqueta);

        p.setPen(textoSecundario);
        p.setFont(QFont(QStringLiteral("Segoe UI"), 8));
        p.drawText(fila.adjusted(12, kRowH / 2 - 2, -12, -4),
                   Qt::AlignLeft | Qt::AlignVCenter, bloque.detalle);

        if (bloque.severidad != TurnoVisual::Severidad::Ok) {
            const QColor color = bloque.severidad == TurnoVisual::Severidad::Error
                                     ? QColor(pal.danger)
                                     : QColor(pal.warning);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QPointF(fila.right() - 15, fila.center().y()), 8, 8);
            p.setPen(Qt::white);
            p.setFont(QFont(QStringLiteral("Segoe UI"), 8, QFont::Bold));
            p.drawText(QRectF(fila.right() - 23, fila.center().y() - 8, 16, 16),
                       Qt::AlignCenter, QStringLiteral("!"));
        }
    }

    static constexpr int kRowH = 54;
    static constexpr int kGap = 8;
    static constexpr int kTop = 8;
    static constexpr int kBottom = 8;
    static constexpr int kTimeW = 58;

    TurnoVisual::Estado m_estado;
};
