#include <QTest>
#include <QTime>
#include <QVector>

#include <backend/data/franja_horaria.hpp>
#include <backend/services/ServicioTurnosEventos.hpp>
#include <backend/services/proyeccion_preferencias.hpp>

namespace
{
EventoDTO evento(const QString& nombre, int posicion, int orden, int duracion,
                 const QTime& inicio = QTime(), const QTime& fin = QTime())
{
    EventoDTO e;
    e.nombre        = nombre;
    e.despuesDeSlot = posicion;
    e.orden         = orden;
    e.duracion      = duracion;
    e.inicio        = inicio;
    e.fin           = fin;
    return e;
}

TurnoDTO turno(const QString& nombre, const QTime& inicio, const QTime& fin, int numSlots)
{
    TurnoDTO t;
    t.nombre   = nombre;
    t.inicio   = inicio;
    t.fin      = fin;
    t.numSlots = numSlots;
    return t;
}

FranjaHoraria franja(int dia, int inicioHora, int inicioMinuto, int finHora, int finMinuto)
{
    return FranjaHoraria{dia, QTime(inicioHora, inicioMinuto), QTime(finHora, finMinuto)};
}
} // namespace

/// La rejilla compartida por disponibilidad y preferencias usa la HORA REAL de
/// cada franja: un evento del turno desplaza los bloques que vienen después.
///
/// Turno de mañana 07:00–12:00 con cuatro franjas de 60 min y un receso de 15
/// min tras la segunda franja (09:00–09:15). Los bloques reales quedan:
///   0: 07:00–08:00, 1: 08:00–09:00, 2: 09:15–10:15, 3: 10:15–11:15.
class TestRejillaHorasReales : public QObject
{
    Q_OBJECT

private slots:
    void sinEvento_laRejillaAnclaEnElInicioDelTurno()
    {
        TurnoDTO manana = turno(QStringLiteral("manana"), QTime(7, 0), QTime(11, 0), 4);
        const QVector<TurnoProyectado> turnos = ordenarTurnos({manana});

        QVERIFY(slotsDeFranja(franja(1, 9, 0, 10, 0), turnos, 60) == QVector<int>({2}));
        QVERIFY(slotsDeFranja(franja(1, 10, 0, 11, 0), turnos, 60) == QVector<int>({3}));
    }

    void conEvento_losBloquesPosterioresSeDesplazan()
    {
        TurnoDTO manana = turno(QStringLiteral("manana"), QTime(7, 0), QTime(12, 0), 4);
        manana.eventos = {evento(QStringLiteral("Receso"), 2, 1, 15,
                                 QTime(9, 0), QTime(9, 15))};

        const QVector<TurnoProyectado> turnos = ordenarTurnos({manana});

        // Los bloques anteriores al receso no cambian.
        QVERIFY(slotsDeFranja(franja(1, 7, 0, 9, 0), turnos, 60) == QVector<int>({0, 1}));
        // El bloque 2 empieza a las 09:15, no a las 09:00.
        QVERIFY(slotsDeFranja(franja(1, 9, 0, 10, 0), turnos, 60).isEmpty());
        QVERIFY(slotsDeFranja(franja(1, 9, 15, 10, 15), turnos, 60) == QVector<int>({2}));
        // El bloque 3 empieza a las 10:15 y termina a las 11:15.
        QVERIFY(slotsDeFranja(franja(1, 10, 15, 11, 15), turnos, 60) == QVector<int>({3}));
        // El rango que cubre los cuatro bloques reales.
        QVERIFY(slotsDeFranja(franja(1, 7, 0, 11, 15), turnos, 60) ==
                QVector<int>({0, 1, 2, 3}));
    }

    void conEvento_elRangoQueTerminaEnElFinNominalNoAlcanzaElUltimoBloque()
    {
        TurnoDTO manana = turno(QStringLiteral("manana"), QTime(7, 0), QTime(12, 0), 4);
        manana.eventos = {evento(QStringLiteral("Receso"), 2, 1, 15)};

        const QVector<TurnoProyectado> turnos = ordenarTurnos({manana});

        // El turno nominal acaba a las 11:00, pero el último bloque real acaba a
        // las 11:15: un rango 07:00–11:00 solo cubre tres bloques enteros.
        QVERIFY(slotsDeFranja(franja(1, 7, 0, 11, 0), turnos, 60) == QVector<int>({0, 1, 2}));
    }

    void variosEventos_acumulanSuDuracion()
    {
        TurnoDTO manana = turno(QStringLiteral("manana"), QTime(7, 0), QTime(13, 0), 4);
        manana.eventos = {
            evento(QStringLiteral("Receso"), 1, 1, 10, QTime(8, 0), QTime(8, 10)),
            evento(QStringLiteral("Acto"), 1, 2, 20, QTime(8, 10), QTime(8, 30)),
        };

        const QVector<TurnoProyectado> turnos = ordenarTurnos({manana});

        // Tras la primera franja hay 30 minutos de eventos: el bloque 1 va de
        // 08:30 a 09:30.
        QVERIFY(slotsDeFranja(franja(1, 8, 30, 9, 30), turnos, 60) == QVector<int>({1}));
        QVERIFY(slotsDeFranja(franja(1, 8, 0, 9, 0), turnos, 60).isEmpty());
    }
};

QTEST_MAIN(TestRejillaHorasReales)
#include "test_rejilla_horas_reales.moc"
