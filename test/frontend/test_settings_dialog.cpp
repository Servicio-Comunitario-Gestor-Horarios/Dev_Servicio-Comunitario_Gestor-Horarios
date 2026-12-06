#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeEdit>
#include <QTimer>

#include <memory>

#include <backend/database/DatabaseManager.hpp>
#include <backend/services/NucleoDatos.hpp>

#include "forms/settings_dialog.hpp"

/// Humo de la ventana de Configuración: la pestaña de turnos refleja la base y
/// los checkboxes de días reflejan `generacion/dias` (1..6, sin domingo).
class TestSettingsDialog : public QObject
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
        // Aísla QSettings del registro del usuario.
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
        QVERIFY(m_db->initialize(m_dbDir->filePath(QStringLiteral("config.db"))));
        m_nucleo.reset(new NucleoDatos(m_db->database()));
    }

    void cleanup()
    {
        m_nucleo.reset();
        m_db->close();
        m_db.reset();
        m_dbDir.reset();
    }

    void cargaLosTurnosEnLaTabla()
    {
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Mañana"), QTime(7, 0),
                                     QTime(9, 55), 5)
                    .ok);
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Tarde"), QTime(13, 0),
                                     QTime(15, 55), 5)
                    .ok);

        SettingsDialog dialogo;
        dialogo.setNucleoDatos(m_nucleo.get());

        auto* tabla = dialogo.findChild<QTableWidget*>(QStringLiteral("TurnosTable"));
        QVERIFY(tabla);
        QCOMPARE(tabla->rowCount(), 2);
        QCOMPARE(tabla->item(0, 0)->text(), QStringLiteral("Mañana"));
        QCOMPARE(tabla->item(1, 0)->text(), QStringLiteral("Tarde"));
        QCOMPARE(tabla->item(0, 3)->text(), QStringLiteral("5"));
        QCOMPARE(tabla->item(0, 5)->text(), QStringLiteral("✓"));
        QCOMPARE(tabla->item(1, 5)->text(), QStringLiteral("✓"));

        auto* resumen = dialogo.findChild<QLabel*>(
            QStringLiteral("SettingsTurnosSummary"));
        QVERIFY(resumen);
        QVERIFY(resumen->text().contains(QStringLiteral("2 válidos")));
    }

    void estado_de_turnos_se_recalcula_con_la_duracion()
    {
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Mañana"), QTime(7, 0),
                                     QTime(9, 55), 5)
                    .ok);

        SettingsDialog dialogo;
        dialogo.setNucleoDatos(m_nucleo.get());

        auto* tabla = dialogo.findChild<QTableWidget*>(
            QStringLiteral("TurnosTable"));
        QVERIFY(tabla);
        QCOMPARE(tabla->item(0, 5)->text(), QStringLiteral("✓"));

        auto* duracion = dialogo.findChild<QSpinBox*>(
            QStringLiteral("SettingsDurationSpin"));
        QVERIFY(duracion);
        duracion->setValue(90);

        QCOMPARE(tabla->item(0, 5)->text(), QStringLiteral("✕"));

        auto* resumen = dialogo.findChild<QLabel*>(
            QStringLiteral("SettingsTurnosSummary"));
        QVERIFY(resumen);
        QVERIFY(resumen->text().contains(QStringLiteral("1 con errores")));
    }

    void guardar_desdeLaVentana_persisteLaDuracion()
    {
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Mañana"), QTime(7, 0),
                                     QTime(12, 0), 5)
                    .ok);

        SettingsDialog dialogo;
        dialogo.setNucleoDatos(m_nucleo.get());

        auto* boton = dialogo.findChild<QPushButton*>(
            QStringLiteral("SettingsSaveButton"));
        QVERIFY(boton);
        boton->click();

        QCOMPARE(dialogo.result(), int(QDialog::Accepted));
        const auto configuracion = m_nucleo->configuracionHoraria();
        QVERIFY(configuracion.ok);
        QCOMPARE(configuracion.valor.duracionMinutos, 35);
    }

    void dialogo_de_turno_valida_en_vivo()
    {
        SettingsDialog dialogo;
        dialogo.setNucleoDatos(m_nucleo.get());

        auto* agregar = dialogo.findChild<QPushButton*>(
            QStringLiteral("SettingsAddTurnoButton"));
        QVERIFY(agregar);

        bool interactuado = false;
        bool tituloError = false;
        bool okDeshabilitado = false;
        bool tituloValido = false;
        bool okHabilitado = false;

        QTimer::singleShot(75, [&]() {
            auto* turno =
                qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!turno)
                return;

            auto* nombre = turno->findChild<QLineEdit*>(
                QStringLiteral("TurnoNombre"));
            auto* fin = turno->findChild<QTimeEdit*>(
                QStringLiteral("TurnoFin"));
            auto* franjas = turno->findChild<QSpinBox*>(
                QStringLiteral("TurnoFranjas"));
            auto* titulo = turno->findChild<QLabel*>(
                QStringLiteral("TurnoEstadoTitulo"));
            auto* botones = turno->findChild<QDialogButtonBox*>(
                QStringLiteral("TurnoBotones"));
            if (!nombre || !fin || !franjas || !titulo || !botones)
                return;

            auto* ok = botones->button(QDialogButtonBox::Ok);
            if (!ok)
                return;

            interactuado = true;

            // Inválido: 6 franjas no caben en 07:00–09:00 con D=35.
            nombre->setText(QStringLiteral("Mañana"));
            fin->setTime(QTime(9, 0));
            franjas->setValue(6);
            tituloError = titulo->text().contains(QStringLiteral("No se puede guardar"));
            okDeshabilitado = !ok->isEnabled();

            // Válido: 3 franjas (105 min) en una ventana de 120.
            franjas->setValue(3);
            tituloValido = titulo->text().contains(QStringLiteral("Turno válido"));
            okHabilitado = ok->isEnabled();

            turno->reject();
        });

        agregar->click();

        QVERIFY(interactuado);
        QVERIFY(tituloError);
        QVERIFY(okDeshabilitado);
        QVERIFY(tituloValido);
        QVERIFY(okHabilitado);
    }

    void dialogo_de_turno_avisaElFormatoDe24Horas()
    {
        SettingsDialog dialogo;
        dialogo.setNucleoDatos(m_nucleo.get());

        auto* agregar = dialogo.findChild<QPushButton*>(
            QStringLiteral("SettingsAddTurnoButton"));
        QVERIFY(agregar);

        bool encontrado = false;
        bool menciona24h = false;
        bool mencionaHHmm = false;

        QTimer::singleShot(75, [&]() {
            auto* turno =
                qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!turno)
                return;

            auto* aviso = turno->findChild<QLabel*>(
                QStringLiteral("TurnoFormato24h"));
            if (!aviso)
                return;

            encontrado = true;
            menciona24h = aviso->text().contains(QStringLiteral("24 h"));
            mencionaHHmm = aviso->text().contains(QStringLiteral("HH:mm"));
            turno->reject();
        });

        agregar->click();

        QVERIFY(encontrado);
        QVERIFY(menciona24h);
        QVERIFY(mencionaHHmm);
    }

    void dias_mantienenElTramoContiguoDesdeLunes()
    {
        SettingsDialog dialogo;
        const auto check = [&dialogo](int dia) {
            return dialogo.findChild<QCheckBox*>(
                QStringLiteral("DiaCheck%1").arg(dia));
        };

        // Por defecto, Lunes–Viernes.
        for (int dia = 1; dia <= 5; ++dia)
            QVERIFY2(check(dia)->isChecked(), qPrintable(QString::number(dia)));
        QVERIFY(!check(6)->isChecked());

        // Desmarcar el miércoles arrastra jueves y viernes.
        check(3)->setChecked(false);
        QVERIFY(check(1)->isChecked());
        QVERIFY(check(2)->isChecked());
        QVERIFY(!check(3)->isChecked());
        QVERIFY(!check(4)->isChecked());
        QVERIFY(!check(5)->isChecked());

        // Marcar el viernes vuelve a completar el tramo.
        check(5)->setChecked(true);
        for (int dia = 1; dia <= 5; ++dia)
            QVERIFY(check(dia)->isChecked());
        QVERIFY(!check(6)->isChecked());

        // No se permite dejar la semana vacía: lunes se vuelve a marcar.
        check(1)->setChecked(false);
        QVERIFY(check(1)->isChecked());
        QVERIFY(!check(2)->isChecked());
    }

    void dias_reflejanLaPreferenciaGuardada()
    {
        {
            QSettings settings(QStringLiteral("LiceoRobertSerra"),
                               QStringLiteral("GestorHorarios"));
            settings.setValue(QStringLiteral("generacion/dias"), 4);
            settings.sync();
        }

        SettingsDialog dialogo;
        for (int dia = 1; dia <= 6; ++dia) {
            auto* check = dialogo.findChild<QCheckBox*>(
                QStringLiteral("DiaCheck%1").arg(dia));
            QVERIFY2(check, qPrintable(QStringLiteral("falta DiaCheck%1").arg(dia)));
            QCOMPARE(check->isChecked(), dia <= 4);
        }

        QSettings settings(QStringLiteral("LiceoRobertSerra"),
                           QStringLiteral("GestorHorarios"));
        settings.remove(QStringLiteral("generacion/dias"));
        settings.sync();
    }
};

QTEST_MAIN(TestSettingsDialog)
#include "test_settings_dialog.moc"
