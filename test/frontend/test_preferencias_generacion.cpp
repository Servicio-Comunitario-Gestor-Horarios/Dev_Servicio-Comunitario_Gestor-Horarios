#include <QTest>

#include "frontend/preferencias_generacion.hpp"

/// Los días planificados son un conteo contiguo desde lunes y nunca incluyen
/// domingo: el valor heredado 7 se normaliza a 6 (Lunes–Sábado).
class TestPreferenciasGeneracion : public QObject
{
    Q_OBJECT

private slots:
    void normalizaDias_alRangoLunesSabado()
    {
        QCOMPARE(PreferenciasGeneracion::normalizarDias(0), 1);
        QCOMPARE(PreferenciasGeneracion::normalizarDias(1), 1);
        QCOMPARE(PreferenciasGeneracion::normalizarDias(5), 5);
        QCOMPARE(PreferenciasGeneracion::normalizarDias(6), 6);
        QCOMPARE(PreferenciasGeneracion::normalizarDias(7), 6);
        QCOMPARE(PreferenciasGeneracion::normalizarDias(99), 6);
    }

    void diasContiguos_soloCuentaDesdeLunesSinHuecos()
    {
        QCOMPARE(PreferenciasGeneracion::diasContiguos({}), 0);
        QCOMPARE(PreferenciasGeneracion::diasContiguos({1}), 1);
        QCOMPARE(PreferenciasGeneracion::diasContiguos({1, 2, 3}), 3);
        QCOMPARE(PreferenciasGeneracion::diasContiguos({2, 3}), 0);   // falta lunes
        QCOMPARE(PreferenciasGeneracion::diasContiguos({1, 2, 4}), 2); // hueco
        QCOMPARE(PreferenciasGeneracion::diasContiguos({1, 2, 3, 4, 5, 6}), 6);
    }
};

QTEST_MAIN(TestPreferenciasGeneracion)
#include "test_preferencias_generacion.moc"
