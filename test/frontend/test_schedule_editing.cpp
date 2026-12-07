#include <QJsonArray>
#include <QJsonObject>
#include <QTest>
#include <QTime>

#include "backend/data/franja_horaria.hpp"
#include "dialogs/schedule_editing.hpp"

namespace {

QJsonObject bloque(const QString& materia, const QString& profesor, const QString& aula)
{
    QJsonObject b;
    b.insert(QStringLiteral("materia"), materia);
    if (!profesor.isEmpty()) b.insert(QStringLiteral("profesor"), profesor);
    if (!aula.isEmpty()) b.insert(QStringLiteral("aula"), aula);
    return b;
}

void poner(QJsonObject& schedule, int dia, int slot, const QJsonObject& b)
{
    QJsonObject d = schedule.value(QString::number(dia)).toObject();
    d.insert(QString::number(slot), b);
    schedule.insert(QString::number(dia), d);
}

/// Coloca un bloque en la sección `index` del primer año; crea secciones vacías si faltan.
void ponerEnSeccion(QJsonObject& root, int index, int dia, int slot, const QJsonObject& b)
{
    QJsonArray years = root.value(QStringLiteral("years")).toArray();
    QJsonObject year = years.at(0).toObject();
    QJsonArray secciones = year.value(QStringLiteral("sections")).toArray();
    while (secciones.size() <= index) {
        QJsonObject s;
        s.insert(QStringLiteral("name"),
                 QStringLiteral("1° %1").arg(
                     QChar(static_cast<ushort>('A' + secciones.size()))));
        s.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
        s.insert(QStringLiteral("schedule"), QJsonObject());
        secciones.append(s);
    }
    QJsonObject seccion = secciones.at(index).toObject();
    QJsonObject schedule = seccion.value(QStringLiteral("schedule")).toObject();
    poner(schedule, dia, slot, b);
    seccion.insert(QStringLiteral("schedule"), schedule);
    secciones[index] = seccion;
    year.insert(QStringLiteral("sections"), secciones);
    years[0] = year;
    root.insert(QStringLiteral("years"), years);
}

QJsonObject rootBase()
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
    QJsonObject tarde;
    tarde.insert(QStringLiteral("nombre"), QStringLiteral("Tarde"));
    tarde.insert(QStringLiteral("inicio"), QStringLiteral("13:00"));
    tarde.insert(QStringLiteral("slot"), QJsonArray{4, 5, 6, 7});
    cuadricula.insert(QStringLiteral("turnos"), QJsonArray{manana, tarde});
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
    poner(schedA, 1, 2, bloque(QStringLiteral("Física"), QStringLiteral("Beto"),
                               QStringLiteral("Aula 2")));
    secA.insert(QStringLiteral("schedule"), schedA);

    QJsonObject secB;
    secB.insert(QStringLiteral("name"), QStringLiteral("1° B"));
    secB.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    QJsonObject schedB;
    poner(schedB, 1, 0, bloque(QStringLiteral("Historia"), QStringLiteral("Carla"),
                               QStringLiteral("Aula 3")));
    secB.insert(QStringLiteral("schedule"), schedB);

    QJsonObject year;
    year.insert(QStringLiteral("year"), 1);
    year.insert(QStringLiteral("name"), QStringLiteral("1° Año"));
    year.insert(QStringLiteral("sections"), QJsonArray{secA, secB});
    root.insert(QStringLiteral("years"), QJsonArray{year});

    QJsonArray teachers;
    for (const QString& nombre : {QStringLiteral("Ana"), QStringLiteral("Beto"),
                                  QStringLiteral("Carla"), QStringLiteral("Dora")}) {
        QJsonObject t;
        t.insert(QStringLiteral("name"), nombre);
        t.insert(QStringLiteral("schedule"), QJsonObject());
        teachers.append(t);
    }
    root.insert(QStringLiteral("teachers"), teachers);
    return root;
}

ScheduleEditing::Catalogos catalogosBase()
{
    ScheduleEditing::Catalogos c;
    c.docentes.append({QStringLiteral("Ana"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.docentes.append({QStringLiteral("Beto"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.docentes.append({QStringLiteral("Carla"),
                       {FranjaHoraria{1, QTime(7, 0), QTime(12, 0)}}});
    c.docentes.append({QStringLiteral("Dora"),
                       {FranjaHoraria{1, QTime(10, 0), QTime(12, 0)}}});

    c.materias.append({QStringLiteral("Matemática"), 1, QStringLiteral("Aula de estudio")});
    c.materias.append({QStringLiteral("Física"), 2, QStringLiteral("Laboratorio")});
    c.materias.append({QStringLiteral("Historia"), 1, QStringLiteral("Aula de estudio")});
    c.materias.append({QStringLiteral("Química"), 2, QStringLiteral("Laboratorio")});
    c.materias.append({QStringLiteral("Educación Física"), 3, QStringLiteral("Cancha")});

    c.aulas.append({QStringLiteral("Aula 1"), 1, QStringLiteral("Aula de estudio")});
    c.aulas.append({QStringLiteral("Aula 2"), 2, QStringLiteral("Laboratorio")});
    c.aulas.append({QStringLiteral("Aula 3"), 1, QStringLiteral("Aula de estudio")});
    c.aulas.append({QStringLiteral("Aula 4"), 1, QStringLiteral("Aula de estudio")});
    c.aulas.append({QStringLiteral("Cancha"), 3, QStringLiteral("Cancha")});
    return c;
}

bool tiene(const QVector<ScheduleEditing::Conflicto>& conflictos,
           ScheduleEditing::TipoConflicto tipo)
{
    for (const auto& c : conflictos)
        if (c.tipo == tipo) return true;
    return false;
}

QJsonObject scheduleDeSeccion(const QJsonObject& root, const QString& nombre)
{
    return ScheduleModel::scheduleOf(root, ScheduleEditing::refSeccion(root, nombre));
}

ScheduleModel::Block bloqueEn(const QJsonObject& root, const QString& seccion,
                              int dia, int slot)
{
    return ScheduleModel::getBlock(scheduleDeSeccion(root, seccion), dia, slot);
}

ScheduleModel::Block bloqueDocente(const QJsonObject& root, const QString& docente,
                                   int dia, int slot)
{
    for (const ScheduleModel::Ref& r : ScheduleModel::allRefs(root)) {
        if (r.kind == ScheduleModel::OwnerKind::Teacher && r.name == docente)
            return ScheduleModel::getBlock(ScheduleModel::scheduleOf(root, r), dia, slot);
    }
    return {};
}

} // namespace

class TestScheduleEditing : public QObject
{
    Q_OBJECT

private slots:
    void agregar_sincronizaSeccionYDocente()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 2;
        plan.franja = 0;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY2(!ScheduleEditing::tieneBloqueantes(conflictos), "no debe haber errores");

        ScheduleEditing::aplicar(root, plan);

        const ScheduleModel::Block enSeccion =
            bloqueEn(root, QStringLiteral("1° B"), 2, 0);
        QCOMPARE(enSeccion.materia, QStringLiteral("Química"));
        QCOMPARE(enSeccion.profesor, QStringLiteral("Dora"));

        const ScheduleModel::Block enDocente =
            bloqueDocente(root, QStringLiteral("Dora"), 2, 0);
        QCOMPARE(enDocente.materia, QStringLiteral("Química"));
        QCOMPARE(enDocente.curso, QStringLiteral("1° B"));
    }

    void agregar_choqueDeDocente_noEsBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        // Ana ya está en 1° A a la misma hora; la franja 1 de 1° B está libre.
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Ana"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 1;
        plan.franja = 1;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::DocenteOcupado));
        QVERIFY(!ScheduleEditing::tieneBloqueantes(conflictos));
    }

    void agregar_choqueDeAula_noEsBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        // Aula 2 está ocupada por Física en 1° A a las 08:20.
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 2"), QString()};
        plan.dia = 1;
        plan.franja = 2;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::AulaOcupada));
        QVERIFY(!ScheduleEditing::tieneBloqueantes(conflictos));
    }

    /// La cancha admite dos clases simultáneas: no debe marcar AulaOcupada con dos.
    void agregar_canchaCompartida_noEsConflicto()
    {
        QJsonObject root = rootBase();
        ponerEnSeccion(root, 0, 2, 0,
                       bloque(QStringLiteral("Educación Física"), QStringLiteral("Ana"),
                              QStringLiteral("Cancha")));

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        plan.despues = ScheduleModel::Block{QStringLiteral("Educación Física"),
                                            QStringLiteral("Carla"),
                                            QStringLiteral("Cancha"), QString()};
        plan.dia = 2;
        plan.franja = 0;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, catalogosBase());
        QVERIFY(!tiene(conflictos, ScheduleEditing::TipoConflicto::AulaOcupada));
        QVERIFY(!ScheduleEditing::tieneBloqueantes(conflictos));
    }

    /// Dos clases en un aula normal siguen siendo conflicto.
    void conflictosGlobales_aulaNormalSigueSiendoConflicto()
    {
        QJsonObject root = rootBase();
        ponerEnSeccion(root, 0, 2, 0,
                       bloque(QStringLiteral("Matemática"), QStringLiteral("Ana"),
                              QStringLiteral("Aula 4")));
        ponerEnSeccion(root, 1, 2, 0,
                       bloque(QStringLiteral("Historia"), QStringLiteral("Carla"),
                              QStringLiteral("Aula 4")));

        const auto conflictos =
            ScheduleEditing::conflictosGlobales(root, catalogosBase());
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::AulaOcupada));
    }

    /// Dos clases en cancha no son conflicto; tres sí (aforo 2).
    void conflictosGlobales_canchaRespetaElAforo()
    {
        QJsonObject root = rootBase();
        ponerEnSeccion(root, 0, 2, 0,
                       bloque(QStringLiteral("Educación Física"), QStringLiteral("Ana"),
                              QStringLiteral("Cancha")));
        ponerEnSeccion(root, 1, 2, 0,
                       bloque(QStringLiteral("Educación Física"), QStringLiteral("Beto"),
                              QStringLiteral("Cancha")));

        auto conflictos = ScheduleEditing::conflictosGlobales(root, catalogosBase());
        QVERIFY(!tiene(conflictos, ScheduleEditing::TipoConflicto::AulaOcupada));

        ponerEnSeccion(root, 2, 2, 0,
                       bloque(QStringLiteral("Educación Física"), QStringLiteral("Carla"),
                              QStringLiteral("Cancha")));
        conflictos = ScheduleEditing::conflictosGlobales(root, catalogosBase());
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::AulaOcupada));
        QString mensaje;
        for (const auto& c : conflictos)
            if (c.tipo == ScheduleEditing::TipoConflicto::AulaOcupada)
                mensaje = c.mensaje;
        QVERIFY2(mensaje.contains(QStringLiteral("aforo es 2")), qPrintable(mensaje));
    }

    void agregar_seccionOcupada_esBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° A");
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 1;
        plan.franja = 0;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::SeccionOcupada));
        QVERIFY(ScheduleEditing::tieneBloqueantes(conflictos));
    }

    void agregar_disponibilidadInsuficiente_noEsBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        // Dora solo está disponible de 10:00 a 12:00.
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 1;
        plan.franja = 1;   // 07:40
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::Disponibilidad));
        QVERIFY(!ScheduleEditing::tieneBloqueantes(conflictos));
    }

    void agregar_tipoDeAulaIncompatible_noEsBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        // Química exige laboratorio y Aula 4 es de estudio.
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 2;
        plan.franja = 0;
        plan.largo = 1;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::TipoAula));
        QVERIFY(!ScheduleEditing::tieneBloqueantes(conflictos));
    }

    void agregar_bloqueDeDosFranjasQueNoCabe_esBloqueante()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Agregar;
        plan.seccion = QStringLiteral("1° B");
        plan.despues = ScheduleModel::Block{QStringLiteral("Química"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 4"), QString()};
        plan.dia = 1;
        plan.franja = 3;   // última franja; no hay una segunda seguida
        plan.largo = 2;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::FranjaInvalida));
        QVERIFY(ScheduleEditing::tieneBloqueantes(conflictos));
    }

    void cambiarDocente_mueveLaCopiaDelDocente()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Editar;
        plan.seccion = QStringLiteral("1° A");
        plan.antes = ScheduleModel::Block{QStringLiteral("Matemática"), QStringLiteral("Ana"),
                                         QStringLiteral("Aula 1"), QString()};
        plan.despues = ScheduleModel::Block{QStringLiteral("Matemática"), QStringLiteral("Dora"),
                                            QStringLiteral("Aula 1"), QString()};
        plan.dia = 1;
        plan.franja = 0;
        plan.largo = 2;

        const auto conflictos = ScheduleEditing::validar(root, plan, cat);
        QVERIFY2(!ScheduleEditing::tieneBloqueantes(conflictos), "edición válida");

        ScheduleEditing::aplicar(root, plan);

        QCOMPARE(bloqueEn(root, QStringLiteral("1° A"), 1, 0).profesor,
                 QStringLiteral("Dora"));
        QCOMPARE(bloqueEn(root, QStringLiteral("1° A"), 1, 1).profesor,
                 QStringLiteral("Dora"));

        QVERIFY(bloqueDocente(root, QStringLiteral("Ana"), 1, 0).isEmpty());
        QVERIFY(bloqueDocente(root, QStringLiteral("Ana"), 1, 1).isEmpty());
        QCOMPARE(bloqueDocente(root, QStringLiteral("Dora"), 1, 0).curso,
                 QStringLiteral("1° A"));
    }

    void eliminar_borraSeccionYDocente()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();
        ScheduleEditing::reconstruirDocentes(root);
        QCOMPARE(bloqueDocente(root, QStringLiteral("Ana"), 1, 0).materia,
                 QStringLiteral("Matemática"));

        ScheduleEditing::Plan plan;
        plan.tipo = ScheduleEditing::TipoEdicion::Eliminar;
        plan.seccion = QStringLiteral("1° A");
        plan.antes = ScheduleModel::Block{QStringLiteral("Matemática"), QStringLiteral("Ana"),
                                         QStringLiteral("Aula 1"), QString()};
        plan.dia = 1;
        plan.franja = 0;
        plan.largo = 2;

        ScheduleEditing::aplicar(root, plan);

        QVERIFY(bloqueEn(root, QStringLiteral("1° A"), 1, 0).isEmpty());
        QVERIFY(bloqueEn(root, QStringLiteral("1° A"), 1, 1).isEmpty());
        QVERIFY(bloqueDocente(root, QStringLiteral("Ana"), 1, 0).isEmpty());
    }

    void reconstruirDocentes_ignoraCopiasViejasYUsaLaSeccion()
    {
        QJsonObject root = rootBase();
        ScheduleEditing::reconstruirDocentes(root);

        QCOMPARE(bloqueDocente(root, QStringLiteral("Ana"), 1, 0).curso,
                 QStringLiteral("1° A"));
        QCOMPARE(bloqueDocente(root, QStringLiteral("Beto"), 1, 2).curso,
                 QStringLiteral("1° A"));
        QCOMPARE(bloqueDocente(root, QStringLiteral("Carla"), 1, 0).curso,
                 QStringLiteral("1° B"));
    }

    void conflictosGlobales_detectaDocenteDuplicado()
    {
        QJsonObject root = rootBase();
        const ScheduleEditing::Catalogos cat = catalogosBase();
        // Ana también en 1° B a la misma hora: choque que ya está en el documento.
        QJsonObject schedB = scheduleDeSeccion(root, QStringLiteral("1° B"));
        poner(schedB, 1, 1, bloque(QStringLiteral("Historia"), QStringLiteral("Ana"),
                                   QStringLiteral("Aula 3")));
        ScheduleModel::setSchedule(root, ScheduleEditing::refSeccion(root, QStringLiteral("1° B")),
                                   schedB);

        const auto conflictos = ScheduleEditing::conflictosGlobales(root, cat);
        QVERIFY(tiene(conflictos, ScheduleEditing::TipoConflicto::DocenteOcupado));
    }
};

QTEST_MAIN(TestScheduleEditing)
#include "test_schedule_editing.moc"
