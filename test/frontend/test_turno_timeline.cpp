#include <QApplication>
#include <QPixmap>
#include <QTest>
#include <QTime>

#include "services/turno_visual.hpp"
#include "widgets/turno_timeline_widget.hpp"

namespace {

TurnoDTO turnoEjemplo()
{
    TurnoDTO t;
    t.nombre = QStringLiteral("Mañana");
    t.inicio = QTime(7, 0);
    t.fin = QTime(9, 30);
    t.numSlots = 3;

    EventoDTO receso;
    receso.nombre = QStringLiteral("Receso");
    receso.despuesDeSlot = 1;
    receso.orden = 1;
    receso.duracion = 10;
    t.eventos = {receso};
    return t;
}

} // namespace

/// Humo del widget de línea de tiempo: pinta un turno válido y un estado vacío
/// sin fallar, y calcula una altura útil para el scroll del editor.
class TestTurnoTimeline : public QObject
{
    Q_OBJECT

private slots:
    void renderizaUnTurnoValido()
    {
        const TurnoVisual::Estado estado =
            TurnoVisual::construir(turnoEjemplo(), 40);

        TurnoTimelineWidget widget;
        widget.setEstado(estado);
        widget.resize(420, 620);

        QPixmap pixmap(widget.size());
        pixmap.fill(Qt::transparent);
        widget.render(&pixmap);

        QVERIFY(!pixmap.isNull());
        QCOMPARE(pixmap.size(), widget.size());
        QVERIFY(widget.sizeHint().height() > 0);
    }

    void estadoVacioNoRompe()
    {
        TurnoTimelineWidget widget;
        widget.setEstado(TurnoVisual::Estado{});
        widget.resize(320, 200);

        QPixmap pixmap(widget.size());
        pixmap.fill(Qt::transparent);
        widget.render(&pixmap);

        QVERIFY(!pixmap.isNull());
    }
};

QTEST_MAIN(TestTurnoTimeline)
#include "test_turno_timeline.moc"
