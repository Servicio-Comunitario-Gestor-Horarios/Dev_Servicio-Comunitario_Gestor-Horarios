#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "services/horario_archivo.hpp"

namespace {

QJsonObject documento(const QString& marca)
{
    QJsonObject datos;
    datos.insert(QStringLiteral("version"), QStringLiteral("2.0"));
    datos.insert(QStringLiteral("marca"), marca);
    datos.insert(QStringLiteral("years"), QJsonArray{});
    return datos;
}

} // namespace

/// Guardado atómico del documento de horarios y respaldo previo.
class TestHorarioArchivo : public QObject
{
    Q_OBJECT

private slots:
    void guardaYRelee()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("horario.json"));

        const auto guardado =
            HorarioArchivo::guardar(ruta, documento(QStringLiteral("uno")), false);
        QVERIFY2(guardado.ok, qPrintable(guardado.error));
        QVERIFY(QFile::exists(ruta));

        QString error;
        const QJsonObject leido = HorarioArchivo::leer(ruta, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(leido.value(QStringLiteral("marca")).toString(),
                 QStringLiteral("uno"));
    }

    void creaRespaldoConElContenidoAnterior()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("horario.json"));

        QVERIFY(HorarioArchivo::guardar(ruta, documento(QStringLiteral("original")),
                                        false)
                    .ok);

        const auto guardado =
            HorarioArchivo::guardar(ruta, documento(QStringLiteral("nuevo")), true);
        QVERIFY2(guardado.ok, qPrintable(guardado.error));
        QVERIFY(!guardado.respaldo.isEmpty());
        QVERIFY(QFile::exists(guardado.respaldo));

        QString error;
        const QJsonObject respaldo = HorarioArchivo::leer(guardado.respaldo, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(respaldo.value(QStringLiteral("marca")).toString(),
                 QStringLiteral("original"));

        const QJsonObject actual = HorarioArchivo::leer(ruta, &error);
        QCOMPARE(actual.value(QStringLiteral("marca")).toString(),
                 QStringLiteral("nuevo"));
    }

    void rutaVaciaFalla()
    {
        const auto guardado =
            HorarioArchivo::guardar(QString(), documento(QStringLiteral("x")), false);
        QVERIFY(!guardado.ok);
        QVERIFY(!guardado.error.isEmpty());
    }

    void jsonInvalidoFalla()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("roto.json"));
        QFile archivo(ruta);
        QVERIFY(archivo.open(QIODevice::WriteOnly));
        archivo.write("{ esto no es json");
        archivo.close();

        QString error;
        const QJsonObject leido = HorarioArchivo::leer(ruta, &error);
        QVERIFY(leido.isEmpty());
        QVERIFY(!error.isEmpty());
    }
};

QTEST_MAIN(TestHorarioArchivo)
#include "test_horario_archivo.moc"
