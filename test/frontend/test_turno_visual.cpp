#include <QTest>
#include <QTime>
#include <QVector>

#include "services/turno_visual.hpp"

namespace {

TurnoDTO turno(const QString& nombre, const QTime& inicio, const QTime& fin, int numSlots)
{
    TurnoDTO t;
    t.nombre = nombre;
    t.inicio = inicio;
    t.fin = fin;
    t.numSlots = numSlots;
    return t;
}

EventoDTO evento(const QString& nombre, int posicion, int orden, int duracion,
                 const QTime& inicio = QTime(), const QTime& fin = QTime())
{
    EventoDTO e;
    e.nombre = nombre;
    e.despuesDeSlot = posicion;
    e.orden = orden;
    e.duracion = duracion;
    e.inicio = inicio;
    e.fin = fin;
    return e;
}

/// Primer problema que contiene `texto`, o nullptr.
const TurnoVisual::Problema* problemaCon(const TurnoVisual::Estado& estado,
                                         const QString& texto)
{
    for (const TurnoVisual::Problema& p : estado.problemas)
        if (p.mensaje.contains(texto))
            return &p;
    return nullptr;
}

} // namespace

/// Modelo visual del turno: secuencia real de franjas, eventos y margen, con
/// severidad y mensajes que la UI usa para colorear y bloquear el guardado.
class TestTurnoVisual : public QObject
{
    Q_OBJECT

private slots:
    void valido_conEventoYMargen()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(9, 30), 3);
        t.eventos = {evento(QStringLiteral("Receso"), 1, 1, 10)};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Ok);
        QCOMPARE(e.margenMinutos, 20);
        QCOMPARE(e.deficitMinutos, 0);
        QVERIFY(e.problemas.isEmpty());

        QCOMPARE(e.bloques.size(), 5);
        QCOMPARE(e.bloques[0].tipo, TurnoVisual::TipoBloque::Franja);
        QCOMPARE(e.bloques[0].inicio, QTime(7, 0));
        QCOMPARE(e.bloques[0].fin, QTime(7, 40));

        QCOMPARE(e.bloques[1].tipo, TurnoVisual::TipoBloque::Evento);
        QCOMPARE(e.bloques[1].etiqueta, QStringLiteral("Receso"));
        QCOMPARE(e.bloques[1].indiceEvento, 0);
        QCOMPARE(e.bloques[1].inicio, QTime(7, 40));
        QCOMPARE(e.bloques[1].fin, QTime(7, 50));

        QCOMPARE(e.bloques[2].inicio, QTime(7, 50));
        QCOMPARE(e.bloques[3].fin, QTime(9, 10));

        QCOMPARE(e.bloques[4].tipo, TurnoVisual::TipoBloque::Margen);
        QCOMPARE(e.bloques[4].inicio, QTime(9, 10));
        QCOMPARE(e.bloques[4].fin, QTime(9, 30));
        QCOMPARE(e.bloques[4].severidad, TurnoVisual::Severidad::Ok);
    }

    void deficit_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(9, 0), 3);
        t.eventos = {evento(QStringLiteral("Receso"), 1, 1, 10)};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Error);
        QCOMPARE(e.deficitMinutos, 10);
        QCOMPARE(e.margenMinutos, -10);
        QVERIFY(problemaCon(e, QStringLiteral("déficit 10")) != nullptr);
    }

    void margenAmplio_esAviso()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(9, 0), 2);

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Aviso);
        QCOMPARE(e.margenMinutos, 40);
        QVERIFY(problemaCon(e, QStringLiteral("Sobran 40 min")) != nullptr);
        QCOMPARE(e.bloques.last().tipo, TurnoVisual::TipoBloque::Margen);
        QCOMPARE(e.bloques.last().severidad, TurnoVisual::Severidad::Aviso);
    }

    void eventoFueraDeVentana_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(10, 0), 3);
        t.eventos = {evento(QStringLiteral("Acto"), 1, 1, 10,
                            QTime(12, 0), QTime(12, 10))};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Error);
        QVERIFY(problemaCon(e, QStringLiteral("ventana de la posición")) != nullptr);

        QCOMPARE(e.bloques[1].tipo, TurnoVisual::TipoBloque::Evento);
        QCOMPARE(e.bloques[1].severidad, TurnoVisual::Severidad::Error);
    }

    void eventosSolapados_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(10, 0), 3);
        t.eventos = {
            evento(QStringLiteral("A"), 1, 1, 10, QTime(7, 40), QTime(7, 50)),
            evento(QStringLiteral("B"), 1, 2, 10, QTime(7, 45), QTime(7, 55)),
        };

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Error);
        QVERIFY(problemaCon(e, QStringLiteral("se solapa")) != nullptr);
        QCOMPARE(e.bloques[1].severidad, TurnoVisual::Severidad::Error);
        QCOMPARE(e.bloques[2].severidad, TurnoVisual::Severidad::Error);
    }

    void posicionFueraDeRango_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(9, 0), 2);
        t.eventos = {evento(QStringLiteral("Acto"), 3, 1, 10)};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QVERIFY(problemaCon(e, QStringLiteral("posición 3")) != nullptr);
        QVERIFY(problemaCon(e, QStringLiteral("entre 0 y 2")) != nullptr);
    }

    void posicionCero_esElActoDeEntradaAntesDeLaFranjaUno()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(8, 30), 2);
        t.eventos = {evento(QStringLiteral("Acto cívico"), 0, 1, 10)};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(e.valido());
        QCOMPARE(e.bloques[0].tipo, TurnoVisual::TipoBloque::Evento);
        QCOMPARE(e.bloques[0].etiqueta, QStringLiteral("Acto cívico"));
        QCOMPARE(e.bloques[0].inicio, QTime(7, 0));
        QCOMPARE(e.bloques[0].fin, QTime(7, 10));
        QCOMPARE(e.bloques[1].tipo, TurnoVisual::TipoBloque::Franja);
        QCOMPARE(e.bloques[1].inicio, QTime(7, 10));
        QCOMPARE(e.margenMinutos, 0);
    }

    void ordenDuplicado_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(10, 0), 3);
        t.eventos = {
            evento(QStringLiteral("A"), 1, 1, 10),
            evento(QStringLiteral("B"), 1, 1, 5),
        };

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QVERIFY(problemaCon(e, QStringLiteral("orden 1")) != nullptr);
    }

    void eventosSinHorasDesplazanLaFranja_esAviso()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(9, 20), 2);
        t.eventos = {
            evento(QStringLiteral("A"), 1, 1, 30),
            evento(QStringLiteral("B"), 1, 2, 30),
        };

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        // El total cabe (2×40 + 60 = 140), pero los eventos de la posición 1
        // ocupan más que su hueco y desplazan la franja siguiente.
        QVERIFY(e.valido());
        QCOMPARE(e.severidad, TurnoVisual::Severidad::Aviso);
        QCOMPARE(e.margenMinutos, 0);
        QVERIFY(problemaCon(e, QStringLiteral("franja siguiente se desplaza")) != nullptr);
    }

    void horaIncompleta_marcaError()
    {
        TurnoDTO t = turno(QStringLiteral("Mañana"), QTime(7, 0), QTime(10, 0), 3);
        t.eventos = {evento(QStringLiteral("Acto"), 1, 1, 10, QTime(7, 40), QTime())};

        const TurnoVisual::Estado e = TurnoVisual::construir(t, 40);

        QVERIFY(!e.valido());
        QVERIFY(problemaCon(e, QStringLiteral("inicio y fin juntos")) != nullptr);
    }
};

QTEST_MAIN(TestTurnoVisual)
#include "test_turno_visual.moc"
