#include <QSet>
#include <QTest>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTime>
#include <memory>

#include <backend/database/DatabaseManager.hpp>
#include <backend/services/ServicioProfesor.hpp>
#include <backend/services/ServicioPreferencias.hpp>

#include <backend/services/ServicioMaterias.hpp>
#include <backend/services/ServicioTiposAula.hpp>

namespace {

/// Id de la fila del tipo general que deja el esquema en una base nueva (RF-1).
int idTipoGeneral(QSqlDatabase& db)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT id FROM TiposAula WHERE clave = 'aula de estudio'"));
    if (!query.exec() || !query.next())
        return -1;
    return query.value(0).toInt();
}

bool crearPlan(QSqlDatabase& db, const QString& codigo)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO PlanEstudio (codigo, nombre) VALUES (:codigo, :nombre)"));
    query.bindValue(QStringLiteral(":codigo"), codigo);
    query.bindValue(QStringLiteral(":nombre"), QStringLiteral("Plan %1").arg(codigo));
    return query.exec();
}

bool vincularMateriaAPlan(QSqlDatabase& db, const QString& codigo, int idMateria)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO PlanEstudio_Materia (codigo_PlanEstudio, id_Materia, curso, horas) "
        "VALUES (:codigo, :idMateria, 1, 4)"));
    query.bindValue(QStringLiteral(":codigo"), codigo);
    query.bindValue(QStringLiteral(":idMateria"), idMateria);
    return query.exec();
}

} // namespace

class TestServicioProfesor : public QObject {
    Q_OBJECT

private slots:
    void init() {
        m_tempDir.reset(new QTemporaryDir());
        QVERIFY(m_tempDir->isValid());

        m_dbManager.reset(new DatabaseManager());
        QString dbPath = m_tempDir->filePath("test_profesor.db");
        QVERIFY(m_dbManager->initialize(dbPath));
        QVERIFY(m_dbManager->isInitialized());

        m_servicio.reset(new ServicioProfesor(m_dbManager->database()));
        m_servicioMaterias.reset(new ServicioMaterias(m_dbManager->database()));

        m_tipos.reset(new ServicioTiposAula(m_dbManager->database()));
        m_idTipoAula = idTipoGeneral(m_dbManager->database());
        QVERIFY(m_idTipoAula > 0);
    }

    void cleanup() {
        m_tipos.reset();
        m_servicioMaterias.reset();
        m_servicio.reset();
        m_dbManager->close();
        m_dbManager.reset();
        m_tempDir.reset();
    }

    // ─── Helpers ────────────────────────────────────────────────────────────

    FranjaHoraria franja(int dia, int hIni, int mIni, int hFin, int mFin) {
        FranjaHoraria f;
        f.dia    = dia;
        f.inicio = QTime(hIni, mIni);
        f.fin    = QTime(hFin, mFin);
        return f;
    }

    bool crearPlanConMateria(const QString& codigo, int idMateria) {
        return crearPlan(m_dbManager->database(), codigo)
            && vincularMateriaAPlan(m_dbManager->database(), codigo, idMateria);
    }

    // ─── crearProfesor ──────────────────────────────────────────────────────

    void crearProfesor_exitoso() {
        auto resultado = m_servicio->crearProfesor(
            "10000001", "Dr. García", "garcia@uni.edu", "555-1234");

        QVERIFY(resultado.ok);
        QCOMPARE(resultado.valor.id,       QString("10000001"));
        QCOMPARE(resultado.valor.nombre,   QString("Dr. García"));
        QCOMPARE(resultado.valor.email,    QString("garcia@uni.edu"));
        QCOMPARE(resultado.valor.telefono, QString("555-1234"));
        QVERIFY(resultado.valor.disponibilidad.isEmpty());
        QVERIFY(resultado.valor.materias.isEmpty());
    }

    void crearProfesor_sinTelefono() {
        auto resultado = m_servicio->crearProfesor(
            "10000002", "Dra. López", "lopez@uni.edu");

        QVERIFY(resultado.ok);
        QVERIFY(resultado.valor.telefono.isEmpty());
    }

    void crearProfesor_idVacio_falla() {
        auto resultado = m_servicio->crearProfesor(
            "", "Dr. García", "garcia@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("ID"));
    }

    void crearProfesor_nombreVacio_falla() {
        auto resultado = m_servicio->crearProfesor(
            "10000003", "   ", "x@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("nombre"));
    }

    void crearProfesor_emailVacio_falla() {
        auto resultado = m_servicio->crearProfesor("10000004", "Dr. X", "");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("email"));
    }

    void crearProfesor_emailInvalido_falla() {
        auto resultado = m_servicio->crearProfesor(
            "10000005", "Dr. X", "sin_arroba_punto");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("formato"));
    }

    void crearProfesor_cedulaCorta_falla() {
        auto resultado = m_servicio->crearProfesor(
            "12345", "Dr. Corto", "corto@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("6 y 9"));
    }

    void crearProfesor_cedulaLarga_falla() {
        auto resultado = m_servicio->crearProfesor(
            "1234567890", "Dr. Largo", "largo@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("6 y 9"));
    }

    void crearProfesor_cedulaNoNumerica_falla() {
        auto resultado = m_servicio->crearProfesor(
            "P001", "Dr. Letras", "letras@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("6 y 9"));
    }

    void crearProfesor_cedulaTodoCeros_falla() {
        auto resultado = m_servicio->crearProfesor(
            "000000", "Dr. Ceros", "ceros@uni.edu");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("todo ceros"));
    }

    void crearProfesor_cedulaSeisDigitos_ok() {
        auto resultado = m_servicio->crearProfesor(
            "123456", "Dr. Seis", "seis@uni.edu");
        QVERIFY(resultado.ok);
        QCOMPARE(resultado.valor.id, QString("123456"));
    }

    void crearProfesor_idDuplicado_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10000100", "Dr. Uno", "uno@uni.edu").ok);

        auto r2 = m_servicio->crearProfesor(
            "10000100", "Dr. Dos", "dos@uni.edu");
        QVERIFY(!r2.ok);
        QCOMPARE(r2.codigoError, -2);
    }

    void crearProfesor_nombreDuplicado_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10000200", "Dr. Repetido", "a@uni.edu").ok);

        auto r2 = m_servicio->crearProfesor(
            "10000201", "Dr. Repetido", "b@uni.edu");
        QVERIFY(!r2.ok);
        QCOMPARE(r2.codigoError, -2);
        QVERIFY(r2.mensajeError.contains("nombre"));
    }

    void crearProfesor_emailDuplicado_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10000300", "Dr. A", "mismo@uni.edu").ok);

        auto r2 = m_servicio->crearProfesor(
            "10000301", "Dr. B", "mismo@uni.edu");
        QVERIFY(!r2.ok);
        QCOMPARE(r2.codigoError, -2);
        QVERIFY(r2.mensajeError.contains("email"));
    }

    // ─── obtenerProfesor ────────────────────────────────────────────────────

    void obtenerProfesor_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10000400", "Dr. Pérez", "perez@uni.edu", "555-0001").ok);

        auto obtenido = m_servicio->obtenerProfesor("10000400");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.nombre,   QString("Dr. Pérez"));
        QCOMPARE(obtenido.valor.email,    QString("perez@uni.edu"));
        QCOMPARE(obtenido.valor.telefono, QString("555-0001"));
    }

    void obtenerProfesor_inexistente_falla() {
        auto resultado = m_servicio->obtenerProfesor("NO-EXISTE");
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -3);
        QVERIFY(resultado.mensajeError.contains("No se encontró"));
    }

    void obtenerProfesor_idVacio_falla() {
        auto resultado = m_servicio->obtenerProfesor("   ");
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("inválido"));
    }

    // ─── listarProfesores ───────────────────────────────────────────────────

    void listarProfesores_ordenadoPorNombre() {
        QVERIFY(m_servicio->crearProfesor("10000001", "Zapata",  "z@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000002", "Álvarez", "a@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000003", "Martínez","m@uni.edu").ok);

        auto lista = m_servicio->listarProfesores().valor;
        QCOMPARE(lista.size(), 3);
        QCOMPARE(lista[0].nombre, QString("Álvarez"));
        QCOMPARE(lista[1].nombre, QString("Martínez"));
        QCOMPARE(lista[2].nombre, QString("Zapata"));
    }

    void listarProfesores_vacio() {
        auto lista = m_servicio->listarProfesores().valor;
        QVERIFY(lista.isEmpty());
    }

    void listarProfesores_ordenConAcentosYMayusculas() {
        QVERIFY(m_servicio->crearProfesor("10000001", "Zapata", "z@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000002", QString::fromUtf8("Álvarez"), "a@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000003", QString::fromUtf8("Martínez"), "m@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000004", QString::fromUtf8("Muñoz"), "n@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000005", "Muro", "r@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000006", "ana", "x@uni.edu").ok);

        const auto lista = m_servicio->listarProfesores();
        QVERIFY(lista.ok);
        QCOMPARE(lista.valor.size(), 6);
        // Orden español: acentos, mayúsculas y ñ (Muñoz antes que Muro).
        QCOMPARE(lista.valor[0].nombre, QString::fromUtf8("Álvarez"));
        QCOMPARE(lista.valor[1].nombre, QString("ana"));
        QCOMPARE(lista.valor[2].nombre, QString::fromUtf8("Martínez"));
        QCOMPARE(lista.valor[3].nombre, QString::fromUtf8("Muñoz"));
        QCOMPARE(lista.valor[4].nombre, QString("Muro"));
        QCOMPARE(lista.valor[5].nombre, QString("Zapata"));
    }

    // ─── actualizarProfesor ─────────────────────────────────────────────────

    void actualizarProfesor_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10000500", "Nombre Viejo", "viejo@uni.edu", "111").ok);

        auto actualizado = m_servicio->actualizarProfesor(
            "10000500", "Nombre Nuevo", "nuevo@uni.edu", "222");

        QVERIFY(actualizado.ok);
        QCOMPARE(actualizado.valor.nombre,   QString("Nombre Nuevo"));
        QCOMPARE(actualizado.valor.email,    QString("nuevo@uni.edu"));
        QCOMPARE(actualizado.valor.telefono, QString("222"));
    }

    void actualizarProfesor_inexistente_falla() {
        auto resultado = m_servicio->actualizarProfesor(
            "10000999", "X", "x@uni.edu", "000");
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -3);
    }

    void actualizarProfesor_nombreDuplicado_falla() {
        QVERIFY(m_servicio->crearProfesor("10000600", "Dr. Uno", "u@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000601", "Dr. Dos", "d@uni.edu").ok);

        auto resultado = m_servicio->actualizarProfesor(
            "10000601", "Dr. Uno", "d@uni.edu", "");
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -2);
    }

    void actualizarProfesor_emailDuplicado_falla() {
        QVERIFY(m_servicio->crearProfesor("10000700", "Dr. A", "a@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10000701", "Dr. B", "b@uni.edu").ok);

        auto resultado = m_servicio->actualizarProfesor(
            "10000701", "Dr. B", "a@uni.edu", "");
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -2);
    }

    // ─── eliminarProfesor ───────────────────────────────────────────────────

    void eliminarProfesor_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10000800", "Dr. Borrar", "b@uni.edu").ok);

        QVERIFY(m_servicio->eliminarProfesor("10000800"));

        auto obtenido = m_servicio->obtenerProfesor("10000800");
        QVERIFY(!obtenido.ok);
    }

    void eliminarProfesor_inexistente_falla() {
        QVERIFY(!m_servicio->eliminarProfesor("10000999"));
    }

    void eliminarProfesor_idVacio_falla() {
        QVERIFY(!m_servicio->eliminarProfesor(""));
        QVERIFY(!m_servicio->eliminarProfesor("   "));
    }

    void eliminarProfesor_borraRelaciones() {
        QVERIFY(m_servicio->crearProfesor(
            "10000900", "Dr. Cascada", "c@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10000900", franja(1, 8, 0, 10, 0)).ok);

        ServicioPreferencias preferencias(m_dbManager->database());
        QVERIFY(preferencias.agregar("10000900", franja(2, 14, 0, 16, 0),
                                     SentidoPreferencia::Evitada).ok);

        auto materia = m_servicioMaterias->crearMateria("Materia Cascada", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));
        QVERIFY(m_servicio->asignarMateria("10000900", materia.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateriaSuplente("10000900", materia.valor.id, "31059"));

        QVERIFY(m_servicio->eliminarProfesor("10000900"));

        // Verificar directamente en la BD que no queden huérfanos
        QSqlQuery q(m_dbManager->database());

        q.prepare("SELECT COUNT(*) FROM Disponibilidad_Profesor WHERE id_Profesor = :id");
        q.bindValue(":id", "10000900");
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toInt(), 0);

        q.prepare("SELECT COUNT(*) FROM Profesor_Materia WHERE id_Profesor = :id");
        q.bindValue(":id", "10000900");
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toInt(), 0);

        q.prepare("SELECT COUNT(*) FROM Profesor_Materia_Suplente WHERE id_Profesor = :id");
        q.bindValue(":id", "10000900");
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toInt(), 0);

        q.prepare("SELECT COUNT(*) FROM Preferencia_Profesor WHERE id_Profesor = :id");
        q.bindValue(":id", "10000900");
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toInt(), 0);
    }

    // ─── agregarDisponibilidad ──────────────────────────────────────────────

    void eliminarProfesor_falloALaMitad_noBorraNada() {
        QVERIFY(m_servicio->crearProfesor(
            "10000950", "Dr. Rollback", "rollback@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10000950", franja(1, 8, 0, 10, 0)).ok);

        ServicioPreferencias preferencias(m_dbManager->database());
        QVERIFY(preferencias.agregar("10000950", franja(2, 14, 0, 16, 0),
                                     SentidoPreferencia::Evitada).ok);

        // El trigger aborta al borrar el docente, después de borrar sus hijas.
        {
            QSqlQuery trigger(m_dbManager->database());
            QVERIFY2(trigger.exec("CREATE TRIGGER fallo_baja BEFORE DELETE ON Profesores "
                                  "BEGIN SELECT RAISE(ABORT, 'fallo simulado'); END;"),
                     qPrintable(trigger.lastError().text()));
        }

        QVERIFY(!m_servicio->eliminarProfesor("10000950"));

        // Rollback: docente, disponibilidad y preferencia siguen intactos.
        QSqlQuery q(m_dbManager->database());
        for (const char* sql : {"SELECT COUNT(*) FROM Profesores WHERE id = '10000950'",
                                "SELECT COUNT(*) FROM Disponibilidad_Profesor "
                                "WHERE id_Profesor = '10000950'",
                                "SELECT COUNT(*) FROM Preferencia_Profesor "
                                "WHERE id_Profesor = '10000950'"}) {
            QVERIFY2(q.exec(QString::fromLatin1(sql)), qPrintable(q.lastError().text()));
            QVERIFY(q.next());
            QCOMPARE(q.value(0).toInt(), 1);
        }

        // Retirado el trigger, la baja vuelve a funcionar.
        QSqlQuery drop(m_dbManager->database());
        QVERIFY(drop.exec("DROP TRIGGER fallo_baja"));
        QVERIFY(m_servicio->eliminarProfesor("10000950"));
    }

    // ─── agregarDisponibilidad ──────────────────────────────────────────────

    void agregarDisponibilidad_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10001000", "Dr. Disp", "d@uni.edu").ok);

        auto resultado = m_servicio->agregarDisponibilidad(
            "10001000", franja(1, 8, 0, 10, 30));

        QVERIFY(resultado.ok);
        QVERIFY(resultado.valor.id > 0);
        QCOMPARE(resultado.valor.franja.dia, 1);
        QCOMPARE(resultado.valor.franja.inicio, QTime(8, 0));
        QCOMPARE(resultado.valor.franja.fin,    QTime(10, 30));
    }

    void agregarDisponibilidad_profesorInexistente_falla() {
        auto resultado = m_servicio->agregarDisponibilidad(
            "NO-EXISTE", franja(1, 8, 0, 10, 0));
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -3);
    }

    void agregarDisponibilidad_idVacio_falla() {
        auto resultado = m_servicio->agregarDisponibilidad(
            "", franja(1, 8, 0, 10, 0));
        QVERIFY(!resultado.ok);
    }

    void agregarDisponibilidad_diaInvalido_falla() {
        QVERIFY(m_servicio->crearProfesor("10001100", "Dr. X", "x@uni.edu").ok);

        auto r1 = m_servicio->agregarDisponibilidad(
            "10001100", franja(-1, 8, 0, 10, 0));
        QVERIFY(!r1.ok);
        QVERIFY(r1.mensajeError.contains("día"));

        auto r2 = m_servicio->agregarDisponibilidad(
            "10001100", franja(7, 8, 0, 10, 0));
        QVERIFY(!r2.ok);
        QVERIFY(r2.mensajeError.contains("día"));
    }

    void agregarDisponibilidad_inicioMayorQueFin_falla() {
        QVERIFY(m_servicio->crearProfesor("10001200", "Dr. X", "x@uni.edu").ok);

        auto resultado = m_servicio->agregarDisponibilidad(
            "10001200", franja(1, 12, 0, 8, 0));
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("anterior"));
    }

    void agregarDisponibilidad_inicioIgualAFin_falla() {
        QVERIFY(m_servicio->crearProfesor("10001300", "Dr. X", "x@uni.edu").ok);

        auto resultado = m_servicio->agregarDisponibilidad(
            "10001300", franja(1, 10, 0, 10, 0));
        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains("anterior"));
    }

    void agregarDisponibilidad_multiplesFranjas() {
        QVERIFY(m_servicio->crearProfesor(
            "10001400", "Dr. Multi", "m@uni.edu").ok);

        QVERIFY(m_servicio->agregarDisponibilidad(
            "10001400", franja(1, 8, 0, 10, 0)).ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10001400", franja(1, 14, 0, 16, 0)).ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10001400", franja(3, 9, 0, 11, 0)).ok);

        auto obtenido = m_servicio->obtenerProfesor("10001400");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.disponibilidad.size(), 3);
        // Ordenado por día, hora_inicio
        QCOMPARE(obtenido.valor.disponibilidad[0].franja.dia, 1);
        QCOMPARE(obtenido.valor.disponibilidad[0].franja.inicio, QTime(8, 0));
        QCOMPARE(obtenido.valor.disponibilidad[1].franja.inicio, QTime(14, 0));
        QCOMPARE(obtenido.valor.disponibilidad[2].franja.dia, 3);
    }

    // ─── Preferencias del docente (RF-3) ───────────────────────────────────

    void obtenerProfesor_incluyePreferenciasSeparadasYOrdenadas() {
        QVERIFY(m_servicio->crearProfesor("10001800", "Dra. Pref", "pref@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad("10001800", franja(1, 8, 0, 10, 0)).ok);

        ServicioPreferencias preferencias(m_dbManager->database());
        QVERIFY(preferencias.agregar("10001800", franja(2, 14, 0, 16, 0),
                                     SentidoPreferencia::Evitada).ok);
        // Coincide con la disponibilidad: son listas distintas (poder frente a querer).
        QVERIFY(preferencias.agregar("10001800", franja(1, 8, 0, 10, 0),
                                     SentidoPreferencia::Preferida).ok);

        auto r = m_servicio->obtenerProfesor("10001800");
        QVERIFY2(r.ok, qPrintable(r.mensajeError));
        QCOMPARE(r.valor.disponibilidad.size(), 1);
        QCOMPARE(r.valor.preferencias.size(), 2);

        // Ordenadas por día y hora de inicio.
        QCOMPARE(r.valor.preferencias[0].franja.dia, 1);
        QCOMPARE(r.valor.preferencias[0].franja.inicio, QTime(8, 0));
        QCOMPARE(r.valor.preferencias[0].sentido, SentidoPreferencia::Preferida);
        QCOMPARE(r.valor.preferencias[1].franja.dia, 2);
        QCOMPARE(r.valor.preferencias[1].sentido, SentidoPreferencia::Evitada);
        QCOMPARE(r.valor.disponibilidad.first().franja.dia, 1);
    }

    void listarProfesores_cargaPreferenciasDeCadaDocente() {
        QVERIFY(m_servicio->crearProfesor("10001900", "Con Pref", "con@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor("10001901", "Sin Pref", "sin@uni.edu").ok);

        ServicioPreferencias preferencias(m_dbManager->database());
        QVERIFY(preferencias.agregar("10001900", franja(3, 9, 0, 11, 0),
                                     SentidoPreferencia::Preferida).ok);

        const auto r = m_servicio->listarProfesores();
        QVERIFY2(r.ok, qPrintable(r.mensajeError));
        for (const ProfesorDTO& dto : r.valor) {
            if (dto.id == QStringLiteral("10001900"))
                QCOMPARE(dto.preferencias.size(), 1);
            if (dto.id == QStringLiteral("10001901"))
                QVERIFY(dto.preferencias.isEmpty());
        }
    }

    void toProfesor_noCopiaLasPreferencias() {
        QVERIFY(m_servicio->crearProfesor("10002000", "Dra. Solver", "solver@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad("10002000", franja(1, 8, 0, 10, 0)).ok);

        auto sinPreferencias = m_servicio->obtenerProfesor("10002000");
        QVERIFY(sinPreferencias.ok);
        const Profesor antes = sinPreferencias.valor.toProfesor();

        ServicioPreferencias preferencias(m_dbManager->database());
        QVERIFY(preferencias.agregar("10002000", franja(2, 14, 0, 16, 0),
                                     SentidoPreferencia::Evitada).ok);

        auto conPreferencias = m_servicio->obtenerProfesor("10002000");
        QVERIFY(conPreferencias.ok);
        QCOMPARE(conPreferencias.valor.preferencias.size(), 1);

        const Profesor despues = conPreferencias.valor.toProfesor();
        // La disponibilidad sí viaja; las preferencias no alteran el modelo del solver.
        QCOMPARE(despues.disponibilidad.size(), 1);
        QCOMPARE(despues.disponibilidad.first().dia, 1);
        QCOMPARE(despues.toJson(), antes.toJson());
    }

    // ─── eliminarDisponibilidad / limpiarDisponibilidad ────────────────────

    void eliminarDisponibilidad_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10001500", "Dr. X", "x@uni.edu").ok);

        auto creada = m_servicio->agregarDisponibilidad(
            "10001500", franja(1, 8, 0, 10, 0));
        QVERIFY(creada.ok);

        QVERIFY(m_servicio->eliminarDisponibilidad(creada.valor.id));

        auto obtenido = m_servicio->obtenerProfesor("10001500");
        QVERIFY(obtenido.ok);
        QVERIFY(obtenido.valor.disponibilidad.isEmpty());
    }

    void eliminarDisponibilidad_idInvalido_falla() {
        QVERIFY(!m_servicio->eliminarDisponibilidad(0));
        QVERIFY(!m_servicio->eliminarDisponibilidad(-5));
    }

    void eliminarDisponibilidad_inexistente_falla() {
        QVERIFY(!m_servicio->eliminarDisponibilidad(9999));
    }

    void limpiarDisponibilidad_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10001600", "Dr. X", "x@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10001600", franja(1, 8, 0, 10, 0)).ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10001600", franja(2, 8, 0, 10, 0)).ok);

        QVERIFY(m_servicio->limpiarDisponibilidad("10001600"));

        auto obtenido = m_servicio->obtenerProfesor("10001600");
        QVERIFY(obtenido.ok);
        QVERIFY(obtenido.valor.disponibilidad.isEmpty());
    }

    void limpiarDisponibilidad_idVacio_falla() {
        QVERIFY(!m_servicio->limpiarDisponibilidad(""));
    }

    // ─── asignarMateria / quitarMateria / limpiarMaterias ──────────────────

    void asignarMateria_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10001700", "Dr. X", "x@uni.edu").ok);

        auto materia = m_servicioMaterias->crearMateria("Álgebra", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(m_servicio->asignarMateria("10001700", materia.valor.id, "31059"));

        auto obtenido = m_servicio->obtenerProfesor("10001700");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materias.size(), 1);
        QCOMPARE(obtenido.valor.materias[0].id, materia.valor.id);
        QCOMPARE(obtenido.valor.materias[0].nombre, QString("Álgebra"));
        QCOMPARE(obtenido.valor.materias[0].plan, QString("31059"));
    }

    void asignarMateria_idempotente() {
        QVERIFY(m_servicio->crearProfesor(
            "10001800", "Dr. X", "x@uni.edu").ok);

        auto materia = m_servicioMaterias->crearMateria("Física", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(m_servicio->asignarMateria("10001800", materia.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateria("10001800", materia.valor.id, "31059"));

        auto obtenido = m_servicio->obtenerProfesor("10001800");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materias.size(), 1); // No duplicado
    }

    void asignarMateria_conPlan_seCarga() {
        QVERIFY(m_servicio->crearProfesor(
            "10001850", "Dr. Plan", "plan@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Matemática", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(m_servicio->asignarMateria("10001850", materia.valor.id,
                                           QStringLiteral("31059")));

        const auto obtenido = m_servicio->obtenerProfesor("10001850");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materias.size(), 1);
        QCOMPARE(obtenido.valor.materias.first().plan, QStringLiteral("31059"));
    }

    void asignarMateria_sinPlan_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10001851", "Dr. Sin Plan", "sin-plan@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Matemática sin plan", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(!m_servicio->asignarMateria("10001851", materia.valor.id, QString()));
        QVERIFY(m_servicio->obtenerProfesor("10001851").valor.materias.isEmpty());
    }

    void asignarMateria_materiaFueraDelPlan_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10001852", "Dr. Fuera", "fuera@uni.edu").ok);
        auto enPlan = m_servicioMaterias->crearMateria("En plan", QString(), m_idTipoAula);
        auto fuera = m_servicioMaterias->crearMateria("Fuera de plan", QString(),
                                                      m_idTipoAula);
        QVERIFY(enPlan.ok && fuera.ok);
        QVERIFY(crearPlanConMateria("31059", enPlan.valor.id));

        QVERIFY(!m_servicio->asignarMateria("10001852", fuera.valor.id, "31059"));
        QVERIFY(m_servicio->obtenerProfesor("10001852").valor.materias.isEmpty());
    }

    void reemplazarMaterias_conservaFilasHeredadasSinPlan() {
        QVERIFY(m_servicio->crearProfesor(
            "10001872", "Dr. Heredado", "heredado@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Heredada", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        // Simula una fila migrada de v8/v9: materia con plan vacío.
        QSqlQuery heredada(m_dbManager->database());
        heredada.prepare(QStringLiteral(
            "INSERT INTO Profesor_Materia "
            "(id_Profesor, id_Materia, codigo_PlanEstudio) "
            "VALUES ('10001872', :idMateria, '')"));
        heredada.bindValue(QStringLiteral(":idMateria"), materia.valor.id);
        QVERIFY2(heredada.exec(), qPrintable(heredada.lastError().text()));

        MateriaAsignadaDTO sinPlan;
        sinPlan.id = materia.valor.id;
        MateriaAsignadaDTO conPlan;
        conPlan.id = materia.valor.id;
        conPlan.plan = QStringLiteral("31059");

        QString error;
        QVERIFY2(m_servicio->reemplazarMaterias("10001872", {sinPlan, conPlan}, error),
                 qPrintable(error));

        const auto obtenido = m_servicio->obtenerProfesor("10001872");
        QCOMPARE(obtenido.valor.materias.size(), 2);
        QSet<QString> planes;
        for (const MateriaAsignadaDTO& m : obtenido.valor.materias)
            planes.insert(m.plan);
        QVERIFY(planes.contains(QString()));
        QVERIFY(planes.contains(QStringLiteral("31059")));
    }

    void asignarMateria_planInexistente_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10001860", "Dr. Plan", "plan2@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Matemática 2", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);

        QVERIFY(!m_servicio->asignarMateria("10001860", materia.valor.id,
                                            QStringLiteral("99999")));
        QVERIFY(m_servicio->obtenerProfesor("10001860").valor.materias.isEmpty());
    }

    void reemplazarMaterias_mismaMateriaEnDosPlanes_permite() {
        QVERIFY(m_servicio->crearProfesor(
            "10001870", "Dr. Plan", "plan3@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Física 2", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));
        QVERIFY(crearPlanConMateria("31060", materia.valor.id));

        MateriaAsignadaDTO primera;
        primera.id = materia.valor.id;
        primera.plan = QStringLiteral("31059");
        MateriaAsignadaDTO segunda;
        segunda.id = materia.valor.id;
        segunda.plan = QStringLiteral("31060");

        QString error;
        QVERIFY2(m_servicio->reemplazarMaterias("10001870", {primera, segunda}, error),
                 qPrintable(error));
        const auto obtenido = m_servicio->obtenerProfesor("10001870");
        QCOMPARE(obtenido.valor.materias.size(), 2);
    }

    void reemplazarMaterias_sinPlan_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10001871", "Dr. Reemplazo", "reemplazo@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Sin plan reemplazo", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        MateriaAsignadaDTO sinPlan;
        sinPlan.id = materia.valor.id;

        QString error;
        QVERIFY(!m_servicio->reemplazarMaterias("10001871", {sinPlan}, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(m_servicio->obtenerProfesor("10001871").valor.materias.isEmpty());
    }

    void quitarMateria_conPlan_borraSoloEsePlan() {
        QVERIFY(m_servicio->crearProfesor(
            "10001880", "Dr. Plan", "plan4@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Química 2", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));
        QVERIFY(crearPlanConMateria("31060", materia.valor.id));

        QVERIFY(m_servicio->asignarMateria("10001880", materia.valor.id,
                                           QStringLiteral("31059")));
        QVERIFY(m_servicio->asignarMateria("10001880", materia.valor.id,
                                           QStringLiteral("31060")));
        QVERIFY(m_servicio->quitarMateria("10001880", materia.valor.id,
                                          QStringLiteral("31059")));

        const auto obtenido = m_servicio->obtenerProfesor("10001880");
        QCOMPARE(obtenido.valor.materias.size(), 1);
        QCOMPARE(obtenido.valor.materias.first().plan, QStringLiteral("31060"));
    }

    void asignarMateria_parametrosInvalidos_falla() {
        auto materia = m_servicioMaterias->crearMateria("Química", QString(), m_idTipoAula);
        QVERIFY(materia.ok);

        QVERIFY(!m_servicio->asignarMateria("", materia.valor.id, "31059"));
        QVERIFY(!m_servicio->asignarMateria("10001900", 0, "31059"));
        QVERIFY(!m_servicio->asignarMateria("10001900", -1, "31059"));
        QVERIFY(!m_servicio->asignarMateria("10001900", materia.valor.id, ""));
    }

    void asignarMateriaPorNombre_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10002000", "Dr. X", "x@uni.edu").ok);

        auto materia = m_servicioMaterias->crearMateria("Cálculo", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(m_servicio->asignarMateriaPorNombre("10002000", "Cálculo", "31059"));

        auto obtenido = m_servicio->obtenerProfesor("10002000");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materias.size(), 1);
        QCOMPARE(obtenido.valor.materias[0].nombre, QString("Cálculo"));
        QCOMPARE(obtenido.valor.materias[0].plan, QString("31059"));
    }

    void asignarMateriaPorNombre_inexistente_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10002100", "Dr. X", "x@uni.edu").ok);
        QVERIFY(crearPlan(m_dbManager->database(), QStringLiteral("31059")));

        QVERIFY(!m_servicio->asignarMateriaPorNombre("10002100", "NoExiste", "31059"));
    }

    void asignarMateriaPorNombre_parametrosInvalidos_falla() {
        QVERIFY(!m_servicio->asignarMateriaPorNombre("", "X", "31059"));
        QVERIFY(!m_servicio->asignarMateriaPorNombre("10000000", "", "31059"));
        QVERIFY(!m_servicio->asignarMateriaPorNombre("10000000", "   ", "31059"));
    }

    void asignarMateriaPorNombre_sinPlan_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10002101", "Dr. X", "x2@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Sin plan nombre", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(!m_servicio->asignarMateriaPorNombre("10002101", "Sin plan nombre",
                                                    QString()));
        QVERIFY(m_servicio->obtenerProfesor("10002101").valor.materias.isEmpty());
    }

    void quitarMateria_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10002200", "Dr. X", "x@uni.edu").ok);

        auto m1 = m_servicioMaterias->crearMateria("Mat A", QString(), m_idTipoAula);
        auto m2 = m_servicioMaterias->crearMateria("Mat B", QString(), m_idTipoAula);
        QVERIFY(m1.ok && m2.ok);
        QVERIFY(crearPlanConMateria("31059", m1.valor.id));
        QVERIFY(vincularMateriaAPlan(m_dbManager->database(), "31059", m2.valor.id));

        QVERIFY(m_servicio->asignarMateria("10002200", m1.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateria("10002200", m2.valor.id, "31059"));

        QVERIFY(m_servicio->quitarMateria("10002200", m1.valor.id, "31059"));

        auto obtenido = m_servicio->obtenerProfesor("10002200");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materias.size(), 1);
        QCOMPARE(obtenido.valor.materias[0].id, m2.valor.id);
    }

    void quitarMateria_noAsignada_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10002300", "Dr. X", "x@uni.edu").ok);

        auto materia = m_servicioMaterias->crearMateria("Sin Asignar", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(!m_servicio->quitarMateria("10002300", materia.valor.id, "31059"));
    }

    void quitarMateria_parametrosInvalidos_falla() {
        QVERIFY(!m_servicio->quitarMateria("", 1));
        QVERIFY(!m_servicio->quitarMateria("10000000", 0));
    }

    void limpiarMaterias_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10002400", "Dr. X", "x@uni.edu").ok);

        auto m1 = m_servicioMaterias->crearMateria("A", QString(), m_idTipoAula);
        auto m2 = m_servicioMaterias->crearMateria("B", QString(), m_idTipoAula);
        QVERIFY(m1.ok && m2.ok);
        QVERIFY(crearPlanConMateria("31059", m1.valor.id));
        QVERIFY(vincularMateriaAPlan(m_dbManager->database(), "31059", m2.valor.id));

        QVERIFY(m_servicio->asignarMateria("10002400", m1.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateria("10002400", m2.valor.id, "31059"));

        QVERIFY(m_servicio->limpiarMaterias("10002400"));

        auto obtenido = m_servicio->obtenerProfesor("10002400");
        QVERIFY(obtenido.ok);
        QVERIFY(obtenido.valor.materias.isEmpty());
    }

    void limpiarMaterias_idVacio_falla() {
        QVERIFY(!m_servicio->limpiarMaterias(""));
    }

    // ─── toProfesor (DTO → value object) ───────────────────────────────────

    void toProfesor_convierteCorrectamente() {
        ProfesorDTO dto;
        dto.id       = "10000000";
        dto.nombre   = "Dr. Test";
        dto.email    = "t@uni.edu";
        dto.telefono = "555";

        DisponibilidadDTO d;
        d.id = 1;
        d.franja = franja(1, 8, 0, 10, 0);
        dto.disponibilidad.append(d);

        MateriaAsignadaDTO m;
        m.id = 10;
        m.nombre = "Matemáticas";
        dto.materias.append(m);

        Profesor p = dto.toProfesor();

        QCOMPARE(p.nombre, QString("Dr. Test"));
        QCOMPARE(p.disponibilidad.size(), 1);
        QCOMPARE(p.disponibilidad[0].dia, 1);
        QCOMPARE(p.materias.size(), 1);
        QCOMPARE(p.materias[0], QString("Matemáticas"));
        // El value object NO lleva id/email/telefono
    }

    // ─── Extracción para solver ────────────────────────────────────────────

    void obtenerTodosParaSolver() {
        QVERIFY(m_servicio->crearProfesor(
            "10002500", "Dr. A", "a@uni.edu").ok);
        QVERIFY(m_servicio->crearProfesor(
            "10002501", "Dr. B", "b@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10002500", franja(1, 8, 0, 10, 0)).ok);

        auto materia = m_servicioMaterias->crearMateria("Mat", QString(), m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));
        QVERIFY(m_servicio->asignarMateria("10002500", materia.valor.id, "31059"));

        auto profesores = m_servicio->obtenerTodosParaSolver();
        QCOMPARE(profesores.size(), 2);

        // Ordenados por nombre: A antes que B
        QCOMPARE(profesores[0].nombre, QString("Dr. A"));
        QCOMPARE(profesores[0].disponibilidad.size(), 1);
        QCOMPARE(profesores[0].materias.size(), 1);
        QCOMPARE(profesores[1].nombre, QString("Dr. B"));
        QVERIFY(profesores[1].disponibilidad.isEmpty());
        QVERIFY(profesores[1].materias.isEmpty());
    }

    void obtenerTodosParaSolver_vacio() {
        auto profesores = m_servicio->obtenerTodosParaSolver();
        QVERIFY(profesores.isEmpty());
    }

    void obtenerProfesorParaSolver_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10002600", "Dr. Solver", "s@uni.edu").ok);
        QVERIFY(m_servicio->agregarDisponibilidad(
            "10002600", franja(2, 14, 0, 18, 0)).ok);

        auto resultado = m_servicio->obtenerProfesorParaSolver("10002600");
        QVERIFY(resultado.ok);
        QCOMPARE(resultado.valor.nombre, QString("Dr. Solver"));
        QCOMPARE(resultado.valor.disponibilidad.size(), 1);
        QCOMPARE(resultado.valor.disponibilidad[0].dia, 2);
    }

    void obtenerProfesorParaSolver_inexistente_falla() {
        auto resultado = m_servicio->obtenerProfesorParaSolver("NO-EXISTE");
        QVERIFY(!resultado.ok);
        QCOMPARE(resultado.codigoError, -3);
    }

    void reemplazarDisponibilidad_exitoso() {
        QVERIFY(m_servicio->crearProfesor(
            "10002700", "Dr. Reemplazo", "r@uni.edu").ok);

        QVector<FranjaHoraria> franjas;
        franjas.append(franja(1, 7, 0, 8, 0));
        franjas.append(franja(2, 9, 0, 10, 0));

        QString error;
        QVERIFY(m_servicio->reemplazarDisponibilidad("10002700", franjas, error));
        QVERIFY2(error.isEmpty(), qPrintable(error));

        auto obtenido = m_servicio->obtenerProfesor("10002700");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.disponibilidad.size(), 2);

        QVERIFY(m_servicio->reemplazarDisponibilidad("10002700", {}, error));
        QVERIFY(m_servicio->obtenerProfesor("10002700").valor.disponibilidad.isEmpty());
    }

    void reemplazarDisponibilidad_franjaInvalida_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10002701", "Dr. Inválido", "inv@uni.edu").ok);

        QVector<FranjaHoraria> franjas;
        franjas.append(franja(1, 10, 0, 9, 0));

        QString error;
        QVERIFY(!m_servicio->reemplazarDisponibilidad("10002701", franjas, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(m_servicio->obtenerProfesor("10002701").valor.disponibilidad.isEmpty());
    }

    void materiasSuplentes_crudYSeCarganEnObtenerProfesor() {
        QVERIFY(m_servicio->crearProfesor(
            "10002800", "Dr. Suplente", "sup@uni.edu").ok);
        auto mat1 = m_servicioMaterias->crearMateria("Historia", QString(), m_idTipoAula);
        auto mat2 = m_servicioMaterias->crearMateria("Geografía", QString(), m_idTipoAula);
        QVERIFY(mat1.ok && mat2.ok);
        QVERIFY(crearPlanConMateria("31059", mat1.valor.id));
        QVERIFY(vincularMateriaAPlan(m_dbManager->database(), "31059", mat2.valor.id));

        QVERIFY(m_servicio->asignarMateriaSuplente("10002800", mat1.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateriaSuplente("10002800", mat2.valor.id, "31059"));
        QVERIFY(m_servicio->asignarMateriaSuplente("10002800", mat1.valor.id, "31059")); // idempotente

        auto obtenido = m_servicio->obtenerProfesor("10002800");
        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.materiasSuplentes.size(), 2);
        QVERIFY(obtenido.valor.materias.isEmpty());

        QVector<MateriaAsignadaDTO> ids;
        MateriaAsignadaDTO seleccion;
        seleccion.id = mat1.valor.id;
        seleccion.plan = QStringLiteral("31059");
        ids.append(seleccion);
        QString error;
        QVERIFY(m_servicio->reemplazarMateriasSuplentes("10002800", ids, error));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        obtenido = m_servicio->obtenerProfesor("10002800");
        QCOMPARE(obtenido.valor.materiasSuplentes.size(), 1);
        QCOMPARE(obtenido.valor.materiasSuplentes.first().nombre, QString("Historia"));

        QVERIFY(m_servicio->limpiarMateriasSuplentes("10002800"));
        QVERIFY(m_servicio->obtenerProfesor("10002800").valor.materiasSuplentes.isEmpty());
    }

    void asignarMateriaSuplente_sinPlan_falla() {
        QVERIFY(m_servicio->crearProfesor(
            "10002801", "Dr. Suplente", "sup2@uni.edu").ok);
        auto materia = m_servicioMaterias->crearMateria("Suplente sin plan", QString(),
                                                        m_idTipoAula);
        QVERIFY(materia.ok);
        QVERIFY(crearPlanConMateria("31059", materia.valor.id));

        QVERIFY(!m_servicio->asignarMateriaSuplente("10002801", materia.valor.id, QString()));
        QVERIFY(m_servicio->obtenerProfesor("10002801").valor.materiasSuplentes.isEmpty());

        QVector<MateriaAsignadaDTO> ids;
        MateriaAsignadaDTO seleccion;
        seleccion.id = materia.valor.id;
        ids.append(seleccion);
        QString error;
        QVERIFY(!m_servicio->reemplazarMateriasSuplentes("10002801", ids, error));
        QVERIFY(!error.isEmpty());
    }

private:
    std::unique_ptr<QTemporaryDir>       m_tempDir;
    std::unique_ptr<DatabaseManager>     m_dbManager;
    std::unique_ptr<ServicioProfesor>    m_servicio;
    std::unique_ptr<ServicioMaterias>    m_servicioMaterias;
    std::unique_ptr<ServicioTiposAula>   m_tipos;
    int                                  m_idTipoAula = -1;
};

QTEST_MAIN(TestServicioProfesor)
#include "test_servicio_profesor.moc"
