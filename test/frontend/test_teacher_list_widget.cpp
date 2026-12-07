#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include <backend/database/DatabaseManager.hpp>
#include <backend/services/NucleoDatos.hpp>

#include "forms/teacher_form_dialog.hpp"
#include "services/preferencias_docente_ui.hpp"
#include "services/rejilla_docente.hpp"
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

    void rejilla_incluyeElActoDeEntradaYDesplazaLasFranjas()
    {
        QVERIFY(m_nucleo->agregarEvento(QStringLiteral("Mañana"),
                                        QStringLiteral("Acto cívico"), 0, 10,
                                        QTime(7, 0), QTime(7, 10))
                    .ok);
        QVERIFY(m_nucleo->agregarEvento(QStringLiteral("Mañana"),
                                        QStringLiteral("Receso"), 2, 10,
                                        QTime(8, 20), QTime(8, 30))
                    .ok);

        TeacherListWidget widget;
        widget.setNucleoDatos(m_nucleo.get());

        auto* grid = widget.findChild<QTableWidget*>(
            QStringLiteral("AvailabilityGrid"));
        QVERIFY(grid);

        // Turno 07:00–12:00, 5 franjas de 35 min, acto de 10 min y receso tras
        // la franja 2. Las horas son reales: la franja 1 empieza a las 07:10.
        QCOMPARE(grid->rowCount(), 7);
        QVERIFY2(grid->verticalHeaderItem(0)->text().contains(
                     QStringLiteral("Acto cívico")),
                 qPrintable(grid->verticalHeaderItem(0)->text()));
        QVERIFY2(grid->verticalHeaderItem(0)->text().contains(
                     QStringLiteral("07:00 - 07:10")),
                 qPrintable(grid->verticalHeaderItem(0)->text()));
        QCOMPARE(grid->verticalHeaderItem(1)->text(),
                 QStringLiteral("07:10 - 07:45"));
        QCOMPARE(grid->verticalHeaderItem(2)->text(),
                 QStringLiteral("07:45 - 08:20"));
        QVERIFY2(grid->verticalHeaderItem(3)->text().contains(
                     QStringLiteral("Receso")),
                 qPrintable(grid->verticalHeaderItem(3)->text()));
        QVERIFY2(grid->verticalHeaderItem(3)->text().contains(
                     QStringLiteral("08:20 - 08:30")),
                 qPrintable(grid->verticalHeaderItem(3)->text()));
        QCOMPARE(grid->verticalHeaderItem(4)->text(),
                 QStringLiteral("08:30 - 09:05"));
    }

    void rejilla_sinActo_empiezaEnElInicioDelTurno()
    {
        const TurnoDTO turno = m_nucleo->obtenerTurno(QStringLiteral("Mañana")).valor;
        const QVector<RejillaDocente::Fila> filas =
            RejillaDocente::filas({turno}, 35);

        QVERIFY(!filas.isEmpty());
        QVERIFY(!filas.first().receso);
        QCOMPARE(filas.first().inicioSlot, QTime(7, 0));
        QCOMPARE(filas.first().finSlot, QTime(7, 35));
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

    void formularioDocente_enterDisparaGuardarYNoCancelar()
    {
        gestor::frontend::forms::TeacherFormDialog dialogo;
        dialogo.show();
        QApplication::processEvents();

        QLineEdit* cedula = nullptr;
        QLineEdit* nombre = nullptr;
        QLineEdit* email = nullptr;
        for (QLineEdit* campo : dialogo.findChildren<QLineEdit*>()) {
            if (campo->placeholderText().contains(QStringLiteral("Solo números")))
                cedula = campo;
            else if (campo->placeholderText() == QStringLiteral("Nombre completo"))
                nombre = campo;
            else if (campo->placeholderText().contains(QStringLiteral("correo@")))
                email = campo;
        }
        QVERIFY(cedula && nombre && email);
        cedula->setText(QStringLiteral("12345678"));
        nombre->setText(QStringLiteral("Ana Pérez"));
        email->setText(QStringLiteral("ana@test.com"));

        QPushButton* guardar = nullptr;
        QPushButton* cancelar = nullptr;
        for (QPushButton* boton : dialogo.findChildren<QPushButton*>()) {
            if (boton->text() == QStringLiteral("Guardar"))
                guardar = boton;
            else if (boton->text() == QStringLiteral("Cancelar"))
                cancelar = boton;
        }
        QVERIFY(guardar && cancelar);
        QVERIFY(guardar->isDefault());
        QVERIFY(!cancelar->autoDefault());

        QSignalSpy guardados(
            &dialogo, &gestor::frontend::forms::TeacherFormDialog::profesorGuardado);
        dialogo.activateWindow();
        cedula->setFocus();
        QApplication::processEvents();
        QTest::keyClick(cedula, Qt::Key_Return);

        QCOMPARE(guardados.count(), 1);
        // El formulario no se cierra solo: la vista lo acepta tras guardar en la base.
        QVERIFY(dialogo.isVisible());
    }

    void formularioDocente_editaCedulaHeredadaSinValidarlaComoNueva()
    {
        gestor::frontend::forms::TeacherFormDialog dialogo;
        dialogo.setDocentesExistentes({{QStringLiteral("P001"),
                                       QStringLiteral("Docente heredado")}},
                                      QStringLiteral("P001"));
        dialogo.cargarDatos(QStringLiteral("P001"), QStringLiteral("Docente heredado"),
                            QStringLiteral("legacy@test.com"), QString());

        QSignalSpy guardados(
            &dialogo, &gestor::frontend::forms::TeacherFormDialog::profesorGuardado);
        QVERIFY(QMetaObject::invokeMethod(&dialogo, "guardarProfesor"));
        QCOMPARE(guardados.count(), 1);
        QCOMPARE(dialogo.cedula(), QStringLiteral("P001"));
    }

    void tablaDocentes_columnasTurnoPlanesYFiltros()
    {
        PreferenciasDocenteUI::usarOrganizacion(
            QStringLiteral("LiceoRobertSerraPruebaTabla"),
            QStringLiteral("GestorHorariosPruebaTabla"));
        PreferenciasDocenteUI::limpiar();

        int idGeneral = -1;
        const auto tipos = m_nucleo->listarTiposAula();
        QVERIFY(tipos.ok);
        for (const TipoAulaDTO& tipo : tipos.valor) {
            if (tipo.nombre == QStringLiteral("Aula de estudio"))
                idGeneral = tipo.id;
        }
        QVERIFY(idGeneral > 0);

        auto materia = m_nucleo->crearMateria(QStringLiteral("Matemática"), QString(),
                                              idGeneral);
        QVERIFY(materia.ok);
        QVERIFY(m_nucleo->crearPlanCompleto(
            QStringLiteral("31059"), QStringLiteral("Plan A"), QString(),
            {PlanMateriaDTO{materia.valor.id, 1, 4}}).ok);
        QVERIFY(m_nucleo->crearTurno(QStringLiteral("Tarde"), QTime(13, 0),
                                     QTime(18, 0), 5).ok);

        QVERIFY(m_nucleo->crearDocente(QStringLiteral("10000001"),
                                       QStringLiteral("Ana Pérez"),
                                       QStringLiteral("ana@test.com")).ok);
        QVERIFY(m_nucleo->crearDocente(QStringLiteral("10000002"),
                                       QStringLiteral("José Núñez"),
                                       QStringLiteral("jose@test.com")).ok);
        QVERIFY(m_nucleo->crearDocente(QStringLiteral("10000003"),
                                       QStringLiteral("Luis Gómez"),
                                       QStringLiteral("luis@test.com")).ok);
        QVERIFY(m_nucleo->asignarMateriaPorNombre(QStringLiteral("10000001"),
                                                  QStringLiteral("Matemática"),
                                                  QStringLiteral("31059")));
        QVERIFY(m_nucleo->asignarMateriaPorNombre(QStringLiteral("10000003"),
                                                  QStringLiteral("Matemática"),
                                                  QStringLiteral("31059")));

        PreferenciasDocenteUI::Preferencia manana;
        manana.turno = QStringLiteral("Mañana");
        PreferenciasDocenteUI::guardar(QStringLiteral("10000001"), manana);
        PreferenciasDocenteUI::Preferencia tarde;
        tarde.turno = QStringLiteral("Tarde");
        PreferenciasDocenteUI::guardar(QStringLiteral("10000003"), tarde);

        TeacherListWidget widget;
        widget.setNucleoDatos(m_nucleo.get());

        auto* tabla = widget.findChild<QTableWidget*>(QStringLiteral("TeacherTable"));
        QVERIFY(tabla);
        QCOMPARE(tabla->columnCount(), 7);
        QCOMPARE(tabla->horizontalHeaderItem(4)->text(), QStringLiteral("Turno"));
        QCOMPARE(tabla->horizontalHeaderItem(5)->text(), QStringLiteral("Planes"));

        const auto filaDe = [tabla](const QString& nombre) {
            for (int fila = 0; fila < tabla->rowCount(); ++fila) {
                if (tabla->item(fila, 1) && tabla->item(fila, 1)->text() == nombre)
                    return fila;
            }
            return -1;
        };
        const int filaAna = filaDe(QStringLiteral("Ana Pérez"));
        const int filaJose = filaDe(QStringLiteral("José Núñez"));
        const int filaLuis = filaDe(QStringLiteral("Luis Gómez"));
        QVERIFY(filaAna >= 0);
        QVERIFY(filaJose >= 0);
        QVERIFY(filaLuis >= 0);
        QCOMPARE(tabla->item(filaAna, 4)->text(), QStringLiteral("Mañana"));
        QCOMPARE(tabla->item(filaAna, 5)->text(), QStringLiteral("31059"));

        auto* buscar = widget.findChild<QLineEdit*>(QStringLiteral("TeacherSearch"));
        QVERIFY(buscar);
        buscar->setText(QStringLiteral("nunez"));
        QVERIFY(tabla->isRowHidden(filaAna));
        QVERIFY(!tabla->isRowHidden(filaJose));
        QVERIFY(tabla->isRowHidden(filaLuis));

        buscar->clear();
        auto* filtroTurno =
            widget.findChild<QComboBox*>(QStringLiteral("TeacherTurnoFilter"));
        QVERIFY(filtroTurno);
        const int indiceTarde = filtroTurno->findData(QStringLiteral("Tarde"));
        QVERIFY(indiceTarde > 0);
        filtroTurno->setCurrentIndex(indiceTarde);
        QVERIFY(tabla->isRowHidden(filaAna));
        QVERIFY(tabla->isRowHidden(filaJose));
        QVERIFY(!tabla->isRowHidden(filaLuis));

        PreferenciasDocenteUI::limpiar();
        PreferenciasDocenteUI::usarOrganizacion(QStringLiteral("LiceoRobertSerra"),
                                                QStringLiteral("GestorHorarios"));
    }

    void preferenciasDocente_migraLaClaveAnteriorALaCedulaNormalizada()
    {
        PreferenciasDocenteUI::usarOrganizacion(
            QStringLiteral("LiceoRobertSerraPruebaMigracion"),
            QStringLiteral("GestorHorariosPruebaMigracion"));
        PreferenciasDocenteUI::limpiar();

        {
            QSettings settings(QStringLiteral("LiceoRobertSerraPruebaMigracion"),
                               QStringLiteral("GestorHorariosPruebaMigracion"));
            settings.setValue(QStringLiteral("docentes/1/turno"), QStringLiteral("Mañana"));
            settings.setValue(QStringLiteral("docentes/1/plan"), QStringLiteral("31059"));
            settings.setValue(QStringLiteral("docentes/1/anio"), 3);
            settings.sync();
        }

        const PreferenciasDocenteUI::Preferencia recuperada =
            PreferenciasDocenteUI::leer(QStringLiteral("00000001"));
        QCOMPARE(recuperada.turno, QStringLiteral("Mañana"));
        QCOMPARE(recuperada.plan, QStringLiteral("31059"));
        QCOMPARE(recuperada.anio, 3);

        QSettings settings(QStringLiteral("LiceoRobertSerraPruebaMigracion"),
                           QStringLiteral("GestorHorariosPruebaMigracion"));
        QVERIFY(!settings.contains(QStringLiteral("docentes/1/turno")));
        QVERIFY(settings.contains(QStringLiteral("docentes/00000001/turno")));
        QCOMPARE(settings.value(QStringLiteral("docentes/00000001/turno")).toString(),
                 QStringLiteral("Mañana"));

        PreferenciasDocenteUI::limpiar();
        PreferenciasDocenteUI::usarOrganizacion(QStringLiteral("LiceoRobertSerra"),
                                                QStringLiteral("GestorHorarios"));
    }
};

QTEST_MAIN(TestTeacherListWidget)
#include "test_teacher_list_widget.moc"
