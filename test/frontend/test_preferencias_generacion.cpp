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
};

QTEST_MAIN(TestPreferenciasGeneracion)
#include "test_preferencias_generacion.moc"
