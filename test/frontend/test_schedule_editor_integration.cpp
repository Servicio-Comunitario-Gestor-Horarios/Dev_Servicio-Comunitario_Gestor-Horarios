#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTime>

#include "backend/data/franja_horaria.hpp"
#include "dialogs/schedule_editing.hpp"
#include "dialogs/teacher_schedule_dialog.hpp"
#include "services/horario_archivo.hpp"

namespace {

QJsonObject bloque(const QString& materia, const QString& profesor, const QString& aula)
{
    QJsonObject b;
    b.insert(QStringLiteral("materia"), materia);
    b.insert(QStringLiteral("profesor"), profesor);
    b.insert(QStringLiteral("aula"), aula);
    return b;
}

void poner(QJsonObject& schedule, int dia, int slot, const QJsonObject& b)
{
    QJsonObject d = schedule.value(QString::number(dia)).toObject();
    d.insert(QString::number(slot), b);
    schedule.insert(QString::number(dia), d);
}

QJsonObject root()
{
    QJsonObject root;
    QJsonObject cuadricula;
    cuadricula.insert(QStringLiteral("duracion_minutos"), 40);
    cuadricula.insert(QStringLiteral("num_dias"), 5);
    cuadricula.insert(QStringLiteral("num_slots_dia"), 8);
    QJsonObject manana;
    manana.insert(QStringLiteral("nombre"), QStringLiteral("Mañana"));
    manana.insert(QStringLiteral("inicio"), QStringLiteral("07:00"));
    manana.insert(QStringLiteral("slot"), QJsonArray{0, 1, 2, 3});
    cuadricula.insert(QStringLiteral("turnos"), QJsonArray{manana});
    cuadricula.insert(QStringLiteral("recesos"), QJsonArray{});
    root.insert(QStringLiteral("_cuadricula"), cuadricula);

    QJsonObject secA;
    secA.insert(QStringLiteral("name"), QStringLiteral("1° A"));
    secA.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    QJsonObject schedA;
    poner(schedA, 1, 0, bloque(QStringLiteral("Matemática"), QStringLiteral("Ana"),
                               QStringLiteral("Aula 1")));
    poner(schedA, 1, 1, bloque(QStringLiteral("Matemática"), QStringLiteral("Ana"),
                               QStringLiteral("Aula 1")));
    secA.insert(QStringLiteral("schedule"), schedA);

    QJsonObject year;
    year.insert(QStringLiteral("year"), 1);
    year.insert(QStringLiteral("name"), QStringLiteral("1° Año"));
    year.insert(QStringLiteral("sections"), QJsonArray{secA});
    root.insert(QStringLiteral("years"), QJsonArray{year});

    QJsonObject teacher;
    teacher.insert(QStringLiteral("name"), QStringLiteral("Ana"));
    teacher.insert(QStringLiteral("schedule"), QJsonObject());
    root.insert(QStringLiteral("teachers"), QJsonArray{teacher});

    ScheduleEditing::reconstruirDocentes(root);
    return root;
}

class DialogoTurnos : public TeacherScheduleDialog
{
public:
    using TeacherScheduleDialog::TeacherScheduleDialog;
    QJsonObject documento() const { return m_data; }
};

} // namespace

/// Humo de la integración: mover desde la vista de docente sincroniza la
/// sección y el docente, habilita Guardar y escribe el JSON.
class TestScheduleEditorIntegration : public QObject
{
    Q_OBJECT

private slots:
    void moverYSincronizarDocente()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        DialogoTurnos dialogo(root());
        dialogo.setArchivo(dir.filePath(QStringLiteral("horario.json")));
        dialogo.moveBlock(1, 0, 2, 0);

        const QJsonObject doc = dialogo.documento();
        const ScheduleModel::Ref seccion =
            ScheduleEditing::refSeccion(doc, QStringLiteral("1° A"));
        QVERIFY(seccion.sectionIndex >= 0);

        const QJsonObject schedSeccion = ScheduleModel::scheduleOf(doc, seccion);
        QVERIFY(ScheduleModel::getBlock(schedSeccion, 1, 0).isEmpty());
        QCOMPARE(ScheduleModel::getBlock(schedSeccion, 2, 0).materia,
                 QStringLiteral("Matemática"));

        ScheduleModel::Ref docente;
        docente.kind = ScheduleModel::OwnerKind::Teacher;
        docente.teacherIndex = 0;
        docente.name = QStringLiteral("Ana");
        const QJsonObject schedDocente = ScheduleModel::scheduleOf(doc, docente);
        QCOMPARE(ScheduleModel::getBlock(schedDocente, 2, 0).curso,
                 QStringLiteral("1° A"));

        // Deshacer vuelve al estado anterior y deshabilita el botón.
        QPushButton* deshacer = nullptr;
        for (QPushButton* b : dialogo.findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("Deshacer")) {
                deshacer = b;
                break;
            }
        QVERIFY(deshacer);
        QVERIFY(deshacer->isEnabled());
        deshacer->click();

        const QJsonObject antes = dialogo.documento();
        const ScheduleModel::Ref seccionAntes =
            ScheduleEditing::refSeccion(antes, QStringLiteral("1° A"));
        const QJsonObject schedAntes =
            ScheduleModel::scheduleOf(antes, seccionAntes);
        QCOMPARE(ScheduleModel::getBlock(schedAntes, 1, 0).materia,
                 QStringLiteral("Matemática"));
        QVERIFY(ScheduleModel::getBlock(schedAntes, 2, 0).isEmpty());
    }

    void guardarEscribeElJson()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("horario.json"));

        DialogoTurnos dialogo(root());
        dialogo.setArchivo(ruta);
        dialogo.moveBlock(1, 0, 2, 0);

        // El movimiento se autoguarda: el archivo ya existe sin pulsar Guardar.
        QVERIFY(QFile::exists(ruta));

        QString error;
        const QJsonObject guardado = HorarioArchivo::leer(ruta, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const ScheduleModel::Ref seccion =
            ScheduleEditing::refSeccion(guardado, QStringLiteral("1° A"));
        const QJsonObject schedSeccion =
            ScheduleModel::scheduleOf(guardado, seccion);
        QCOMPARE(ScheduleModel::getBlock(schedSeccion, 2, 0).materia,
                 QStringLiteral("Matemática"));

        // Tras el autoguardado no quedan cambios pendientes.
        auto* guardar = dialogo.findChild<QPushButton*>(
            QStringLiteral("EditSaveBtn"));
        QVERIFY(guardar);
        QVERIFY(!guardar->isEnabled());
    }

    void seleccionarFranjaVacia()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        DialogoTurnos dialogo(root());
        dialogo.setArchivo(dir.filePath(QStringLiteral("horario.json")));

        dialogo.seleccionarFranja(1, 2);
        QCOMPARE(dialogo.diaSeleccionado(), 1);
        QCOMPARE(dialogo.franjaSeleccionada(), 2);

        auto* seleccion = dialogo.findChild<QLabel*>(
            QStringLiteral("EditSelection"));
        QVERIFY(seleccion);
        QVERIFY2(seleccion->text().contains(QStringLiteral("Franja vacía")),
                 qPrintable(seleccion->text()));

        auto* cerrar = dialogo.findChild<QPushButton*>(
            QStringLiteral("EditCloseBtn"));
        QVERIFY(cerrar);
    }
};

QTEST_MAIN(TestScheduleEditorIntegration)
#include "test_schedule_editor_integration.moc"
