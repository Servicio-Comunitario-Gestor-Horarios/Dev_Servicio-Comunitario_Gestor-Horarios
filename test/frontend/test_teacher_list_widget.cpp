#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include <backend/database/DatabaseManager.hpp>
#include <backend/services/NucleoDatos.hpp>

#include "views/teacher_list_widget.hpp"

/// La rejilla de docentes sigue los días planificados (1..6) y se reconstruye
/// al cambiar la configuración, sin depender de una plantilla fija de 5 días.
class TestTeacherListWidget : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
    std::unique_ptr<QTemporaryDir> m_dbDir;
    std::unique_ptr<DatabaseManager> m_db;
    std::unique_ptr<NucleoDatos> m_nucleo;

private slots:
    void initTestCase()
    {
        m_settingsDir.reset(new QTemporaryDir());
        QVERIFY(m_settingsDir->isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           m_settingsDir->path());
    }

    void init()
    {
        m_dbDir.reset(new QTemporaryDir());
        QVERIFY(m_dbDir->isValid());
        m_db.reset(new DatabaseManager());
        QVERIFY(m_db->initialize(m_dbDir->filePath(QStringLiteral("docentes.db"))));
        m_nucleo.reset(new NucleoDatos(m_db->database()));
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Mañana"), QTime(7, 0),
                                     QTime(12, 0), 5)
                    .ok);
    }

    void cleanup()
    {
        QSettings settings(QStringLiteral("LiceoRobertSerra"),
                           QStringLiteral("GestorHorarios"));
        settings.remove(QStringLiteral("generacion/dias"));
        settings.sync();

        m_nucleo.reset();
        m_db->close();
        m_db.reset();
        m_dbDir.reset();
    }

    void rejilla_reflejaLosDiasPlanificados()
    {
        QSettings settings(QStringLiteral("LiceoRobertSerra"),
                           QStringLiteral("GestorHorarios"));
        settings.setValue(QStringLiteral("generacion/dias"), 6);
        settings.sync();

        TeacherListWidget widget;
        widget.setNucleoDatos(m_nucleo.get());

        auto* grid = widget.findChild<QTableWidget*>(
            QStringLiteral("AvailabilityGrid"));
        QVERIFY(grid);
        QCOMPARE(grid->columnCount(), 6);
        QCOMPARE(grid->horizontalHeaderItem(0)->text(), QStringLiteral("Lunes"));
        QCOMPARE(grid->horizontalHeaderItem(5)->text(), QStringLiteral("Sábado"));

        // Al reducir los días, la rejilla se reconstruye al vuelo.
        settings.setValue(QStringLiteral("generacion/dias"), 3);
        settings.sync();
        widget.recargarConfiguracion();

        QCOMPARE(grid->columnCount(), 3);
        QCOMPARE(grid->horizontalHeaderItem(2)->text(), QStringLiteral("Miércoles"));
    }
};

QTEST_MAIN(TestTeacherListWidget)
#include "test_teacher_list_widget.moc"
