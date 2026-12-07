#include <QComboBox>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTest>
#include <QTime>

#include "backend/data/franja_horaria.hpp"
#include "dialogs/schedule_block_dialog.hpp"
#include "dialogs/schedule_editing.hpp"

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
    secA.insert(QStringLiteral("schedule"), schedA);

    QJsonObject secB;
    secB.insert(QStringLiteral("name"), QStringLiteral("1° B"));
    secB.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    QJsonObject schedB;
    poner(schedB, 1, 0, bloque(QStringLiteral("Historia"), QStringLiteral("Carla"),
                               QStringLiteral("Aula 3")));
    poner(schedB, 1, 1, bloque(QStringLiteral("Física"), QStringLiteral("Beto"),
                               QStringLiteral("Aula 4")));
    secB.insert(QStringLiteral("schedule"), schedB);

    QJsonObject year;
    year.insert(QStringLiteral("year"), 1);
    year.insert(QStringLiteral("name"), QStringLiteral("1° Año"));
    year.insert(QStringLiteral("sections"), QJsonArray{secA, secB});
    root.insert(QStringLiteral("years"), QJsonArray{year});

    QJsonArray teachers;
    for (const QString& nombre : {QStringLiteral("Ana"), QStringLiteral("Beto"),
                                  QStringLiteral("Carla")}) {
        QJsonObject t;
        t.insert(QStringLiteral("name"), nombre);
        t.insert(QStringLiteral("schedule"), QJsonObject());
        teachers.append(t);
    }
    root.insert(QStringLiteral("teachers"), teachers);
    return root;
}

ScheduleEditing::Catalogos catalogos()
{
    ScheduleEditing::Catalogos c;
    c.docentes.append({QStringLiteral("Ana"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.docentes.append({QStringLiteral("Beto"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.docentes.append({QStringLiteral("Carla"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.materias.append({QStringLiteral("Matemática"), 1, QStringLiteral("Aula de estudio")});
    c.materias.append({QStringLiteral("Historia"), 1, QStringLiteral("Aula de estudio")});
    c.materias.append({QStringLiteral("Física"), 2, QStringLiteral("Laboratorio")});
    c.aulas.append({QStringLiteral("Aula 1"), 1, QStringLiteral("Aula de estudio")});
    c.aulas.append({QStringLiteral("Aula 3"), 1, QStringLiteral("Aula de estudio")});
    c.aulas.append({QStringLiteral("Aula 4"), 1, QStringLiteral("Aula de estudio")});
    return c;
}

} // namespace

class TestScheduleBlockDialog : public QObject
{
    Q_OBJECT

private slots:
    void validacionEnVivoBloqueaYDesbloquea()
    {
        const QJsonObject doc = root();
        const ScheduleModel::Ref seccion =
            ScheduleEditing::refSeccion(doc, QStringLiteral("1° A"));
        ScheduleBlockDialog dialogo(doc, seccion, {}, 0, 0, true, catalogos());

        auto* seccionCombo = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSection"));
        auto* materia = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSubject"));
        auto* docente = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockTeacher"));
        auto* aula = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockRoom"));
        auto* franja = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSlot"));
        auto* titulo = dialogo.findChild<QLabel*>(
            QStringLiteral("ScheduleBlockStatusTitle"));
        auto* botones = dialogo.findChild<QDialogButtonBox*>(
            QStringLiteral("ScheduleBlockButtons"));
        QVERIFY(seccionCombo);
        QVERIFY(materia);
        QVERIFY(docente);
        QVERIFY(aula);
        QVERIFY(franja);
        QVERIFY(titulo);
        QVERIFY(botones);

        // La sección 1° A ya tiene Matemática en la primera franja.
        QCOMPARE(seccionCombo->currentText(), QStringLiteral("1° A"));
        QCOMPARE(titulo->text(), QStringLiteral("No se puede guardar"));
        QVERIFY(!botones->button(QDialogButtonBox::Ok)->isEnabled());

        // 1° A, segunda franja, Historia/Carla/Aula 3: sin conflictos.
        const int idx = franja->findData(1);
        QVERIFY(idx >= 0);
        franja->setCurrentIndex(idx);
        materia->setCurrentText(QStringLiteral("Historia"));
        docente->setCurrentText(QStringLiteral("Carla"));
        aula->setCurrentText(QStringLiteral("Aula 3"));

        QCOMPARE(titulo->text(), QStringLiteral("Sin conflictos"));
        QVERIFY(botones->button(QDialogButtonBox::Ok)->isEnabled());

        const ScheduleEditing::Plan plan = dialogo.plan();
        QCOMPARE(plan.tipo, ScheduleEditing::TipoEdicion::Agregar);
        QCOMPARE(plan.seccion, QStringLiteral("1° A"));
        QCOMPARE(plan.dia, 1);
        QCOMPARE(plan.franja, 1);
        QCOMPARE(plan.despues.profesor, QStringLiteral("Carla"));
    }

    void avisoSobreescribibleNoBloquea()
    {
        const QJsonObject doc = root();
        const ScheduleModel::Ref seccion =
            ScheduleEditing::refSeccion(doc, QStringLiteral("1° A"));
        ScheduleBlockDialog dialogo(doc, seccion, {}, 0, 0, true, catalogos());

        auto* seccionCombo = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSection"));
        auto* franja = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSlot"));
        auto* materia = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSubject"));
        auto* docente = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockTeacher"));
        auto* aula = dialogo.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockRoom"));
        auto* titulo = dialogo.findChild<QLabel*>(
            QStringLiteral("ScheduleBlockStatusTitle"));
        auto* botones = dialogo.findChild<QDialogButtonBox*>(
            QStringLiteral("ScheduleBlockButtons"));
        QVERIFY(seccionCombo && franja && materia && docente && aula && titulo
                && botones);

        // 1° A, franja 1, con Aula 4: choque de aula, no bloqueante.
        const int idx = franja->findData(1);
        QVERIFY(idx >= 0);
        franja->setCurrentIndex(idx);
        materia->setCurrentText(QStringLiteral("Historia"));
        docente->setCurrentText(QStringLiteral("Ana"));
        aula->setCurrentText(QStringLiteral("Aula 4"));

        // El aula 4 está ocupada por Física en 1° B a la misma hora.
        QCOMPARE(titulo->text(), QStringLiteral("Revisar antes de guardar"));
        QVERIFY(botones->button(QDialogButtonBox::Ok)->isEnabled());
    }

    /// Al editar se ocultan curso/sección, día y franja; al agregar se mantienen.
    void edicionOcultaCamposFijosYAgregarLosMuestra()
    {
        const QJsonObject doc = root();
        const ScheduleModel::Ref seccion =
            ScheduleEditing::refSeccion(doc, QStringLiteral("1° A"));
        const ScheduleModel::Block bloque =
            ScheduleModel::getBlock(ScheduleModel::scheduleOf(doc, seccion), 1, 0);

        ScheduleBlockDialog editar(doc, seccion, bloque, 1, 0, false, catalogos());
        auto* seccionEdit = editar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSection"));
        auto* diaEdit = editar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockDay"));
        auto* franjaEdit = editar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSlot"));
        auto* resumen = editar.findChild<QLabel*>(
            QStringLiteral("ScheduleBlockSummary"));
        QVERIFY(seccionEdit && diaEdit && franjaEdit && resumen);
        QVERIFY(!seccionEdit->isVisibleTo(&editar));
        QVERIFY(!diaEdit->isVisibleTo(&editar));
        QVERIFY(!franjaEdit->isVisibleTo(&editar));
        QVERIFY2(resumen->text().contains(QStringLiteral("Matemática")),
                 qPrintable(resumen->text()));
        QVERIFY2(resumen->text().contains(QStringLiteral("1° A")),
                 qPrintable(resumen->text()));

        ScheduleBlockDialog agregar(doc, seccion, {}, 0, 0, true, catalogos());
        auto* seccionNueva = agregar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSection"));
        auto* diaNuevo = agregar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockDay"));
        auto* franjaNueva = agregar.findChild<QComboBox*>(
            QStringLiteral("ScheduleBlockSlot"));
        QVERIFY(seccionNueva && diaNuevo && franjaNueva);
        QVERIFY(seccionNueva->isVisibleTo(&agregar));
        QVERIFY(diaNuevo->isVisibleTo(&agregar));
        QVERIFY(franjaNueva->isVisibleTo(&agregar));
    }
};

QTEST_MAIN(TestScheduleBlockDialog)
#include "test_schedule_block_dialog.moc"
