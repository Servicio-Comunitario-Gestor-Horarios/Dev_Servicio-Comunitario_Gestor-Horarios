#include <QJsonObject>
#include <QTest>

#include "backend/services/ServicioExportacion.hpp"

using namespace backend;
using namespace backend::services;

/// Exportación CSV/JSON de horarios. La rejilla del CSV sigue los días de la
/// generación (`num_dias`, hasta 6 con sábado) y los slots REALES del turno de
/// cada curso, no un rango fijo por nombre de turno.
class TestServicioExportacion : public QObject
{
    Q_OBJECT

private:
    SolverConfig config;
    HorarioSalida horario;

    void configurarBase(int numDias = 5)
    {
        config = SolverConfig{};
        config.dimensiones.num_dias = numDias;
        config.dimensiones.num_slots_dia = 6;

        TurnoConfig manana;
        manana.nombre = QStringLiteral("manana");
        manana.inicio = QStringLiteral("07:00");
        manana.fin = QStringLiteral("12:00");
        manana.slot = {0, 1, 2, 3, 4, 5};
        config.turnos.turnos = {manana};

        MateriaSolverConfig mat0;
        mat0.nombre = QStringLiteral("Matematica");
        MateriaSolverConfig mat1;
        mat1.nombre = QStringLiteral("Fisica, Avanzada");   // coma para probar el escape
        config.materias = {mat0, mat1};

        ProfesorSolverConfig prof0;
        prof0.nombre = QStringLiteral("Prof. Garcia");
        ProfesorSolverConfig prof1;
        prof1.nombre = QStringLiteral("Prof. Martinez");
        config.profesores = {prof0, prof1};

        AulaSolverConfig aula0;
        aula0.nombre = QStringLiteral("Aula 101");
        config.aulas = {aula0};

        horario = HorarioSalida{};
        CursoOutput curso1A;
        curso1A.turno = QStringLiteral("manana");

        DiaOutput dia0;
        dia0.dia = 0;   // Lunes
        dia0.asignaciones.push_back({0, 0, 0, 0});   // Slot 0: Mat, Garcia, Aula 101
        dia0.asignaciones.push_back({1, 1, 1, 0});   // Slot 1: Fis, Martinez, Aula 101
        curso1A.dias.push_back(dia0);
        horario.horarios[QStringLiteral("1A")] = curso1A;
    }

private slots:
    void init()
    {
        configurarBase();
    }

    void exportarJsonExitoso()
    {
        const QJsonObject json = ServicioExportacion::exportarJson(horario);
        QVERIFY(json.contains(QStringLiteral("horarios")));
        QVERIFY(json[QStringLiteral("horarios")].toObject()
                    .contains(QStringLiteral("1A")));
    }

    void exportarCsvCursosValido()
    {
        const auto res = ServicioExportacion::exportarCsvCursos(horario, config);
        QVERIFY2(res.ok, qPrintable(res.mensajeError));

        const QString csv = res.valor;
        QVERIFY(csv.contains(QStringLiteral("Curso: 1A (Turno: manana)")));
        QVERIFY(csv.contains(
            QStringLiteral("Dia,Slot 0,Slot 1,Slot 2,Slot 3,Slot 4,Slot 5")));
        QVERIFY(csv.contains(
            QStringLiteral("Matematica (Prof. Garcia / Aula 101)")));
        // Escapado de comas en la materia.
        QVERIFY(csv.contains(
            QStringLiteral("\"Fisica, Avanzada (Prof. Martinez / Aula 101)\"")));
    }

    void exportarCsvProfesoresValido()
    {
        const auto res = ServicioExportacion::exportarCsvProfesores(horario, config);
        QVERIFY2(res.ok, qPrintable(res.mensajeError));

        const QString csv = res.valor;
        QVERIFY(csv.contains(QStringLiteral("Profesor: Prof. Garcia")));
        QVERIFY(csv.contains(QStringLiteral("Profesor: Prof. Martinez")));
        QVERIFY(csv.contains(QStringLiteral("1A - Matematica")));
        QVERIFY(csv.contains(QStringLiteral("\"1A - Fisica, Avanzada\"")));
    }

    void errorIndiceFueraDeRango()
    {
        horario.horarios[QStringLiteral("1A")]
            .dias[0]
            .asignaciones.push_back({2, 99, 0, 0});   // Materia 99 no existe

        const auto resCurso =
            ServicioExportacion::exportarCsvCursos(horario, config);
        QVERIFY(!resCurso.ok);
        QVERIFY(resCurso.mensajeError.contains(QStringLiteral("out-of-bounds"))
                || resCurso.mensajeError.contains(QStringLiteral("fuera de rango")));

        const auto resProf =
            ServicioExportacion::exportarCsvProfesores(horario, config);
        QVERIFY(!resProf.ok);
    }

    void csvCursos_seisDiasIncluyeSabado()
    {
        config.dimensiones.num_dias = 6;
        DiaOutput sabado;
        sabado.dia = 5;   // sábado
        sabado.asignaciones.push_back({0, 0, 0, 0});
        horario.horarios[QStringLiteral("1A")].dias.push_back(sabado);

        const auto res = ServicioExportacion::exportarCsvCursos(horario, config);
        QVERIFY2(res.ok, qPrintable(res.mensajeError));

        const QString csv = res.valor;
        QVERIFY(csv.contains(QStringLiteral("Sabado")));
        QVERIFY(!csv.contains(QStringLiteral("Domingo")));
        QVERIFY(csv.contains(
            QStringLiteral("Sabado,Matematica (Prof. Garcia / Aula 101)")));
    }

    void csvProfesores_seisDiasIncluyeSabado()
    {
        config.dimensiones.num_dias = 6;
        DiaOutput sabado;
        sabado.dia = 5;
        sabado.asignaciones.push_back({0, 0, 0, 0});
        horario.horarios[QStringLiteral("1A")].dias.push_back(sabado);

        const auto res = ServicioExportacion::exportarCsvProfesores(horario, config);
        QVERIFY2(res.ok, qPrintable(res.mensajeError));

        const QString csv = res.valor;
        QVERIFY(csv.contains(QStringLiteral("Sabado")));
        QVERIFY(!csv.contains(QStringLiteral("Domingo")));
        QVERIFY(csv.contains(QStringLiteral("Sabado,1A - Matematica")));
    }

    void csvCursos_usaLosSlotsDelTurno()
    {
        TurnoConfig tarde;
        tarde.nombre = QStringLiteral("tarde");
        tarde.inicio = QStringLiteral("13:00");
        tarde.fin = QStringLiteral("18:00");
        tarde.slot = {8, 9, 10, 11, 12, 13};
        config.turnos.turnos.append(tarde);

        horario.horarios[QStringLiteral("1A")].turno = QStringLiteral("tarde");
        horario.horarios[QStringLiteral("1A")].dias[0].asignaciones = {
            {8, 0, 0, 0}};   // slot 8: Matemática, García, Aula 101

        const auto res = ServicioExportacion::exportarCsvCursos(horario, config);
        QVERIFY2(res.ok, qPrintable(res.mensajeError));

        const QString csv = res.valor;
        QVERIFY(csv.contains(
            QStringLiteral("Dia,Slot 8,Slot 9,Slot 10,Slot 11,Slot 12,Slot 13")));
        QVERIFY(!csv.contains(QStringLiteral("Dia,Slot 0,Slot 1")));
        QVERIFY(csv.contains(
            QStringLiteral("Lunes,Matematica (Prof. Garcia / Aula 101)")));
    }
};

QTEST_MAIN(TestServicioExportacion)
#include "test_servicio_exportacion.moc"
