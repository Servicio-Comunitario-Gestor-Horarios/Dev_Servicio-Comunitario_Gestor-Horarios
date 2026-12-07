#include "backend/database/migracion.hpp"
#include "backend/database/tipo_general.hpp"

#include <QDebug>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QVector>

#include "common/tipo_general.hpp"
#include "common/tipos_aula_base.hpp"

namespace
{
    /// Escapa una cadena para usarla como literal SQL entre comillas simples. `CREATE
    /// TRIGGER` no admite parámetros enlazados, así que clave y mensaje se interpolan.
    QString escaparLiteralSql(const QString& valor)
    {
        return QString(valor).replace(QLatin1Char('\''), QStringLiteral("''"));
    }

    /// Ejecuta una sentencia SQL; registra el error si falla.
    bool ejecutar(QSqlQuery& query, const QString& sql)
    {
        if (!query.exec(sql))
        {
            qCritical() << "Error de migracion:" << query.lastError().text();
            return false;
        }

        return true;
    }

    bool aplicar(QSqlDatabase& db)
    {
        QSqlQuery query(db);

        // ── TiposAula (catálogo de tipos de aula) ──
        // `clave` es la forma normalizada del nombre (recorte + plegado Unicode),
        // calculada por el servicio; el índice único va sobre ella para frenar
        // duplicados incluso en escrituras directas («Física»/«FÍSICA»).
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS TiposAula ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "nombre TEXT NOT NULL CHECK(trim(nombre) = nombre AND length(nombre) > 0),"
            "clave TEXT NOT NULL CHECK(length(clave) > 0),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        if (!ejecutar(query,
            "CREATE UNIQUE INDEX IF NOT EXISTS TiposAula_clave ON TiposAula(clave)"
        )) return false;

        // Los tipos básicos del centro forman parte de la creación de la base: o quedan
        // con la estructura, o la transacción se revierte entera. Es idempotente
        // (`OR IGNORE` con el índice único) y el nombre y la clave salen de su definición
        // única (el general, 015 RF-2; laboratorio y cancha, `tipos_aula_base`).
        {
            const struct {
                QString nombre;
                QString clave;
            } kTiposBase[] = {
                {tipo_general::nombre(), tipo_general::clave()},
                {tipos_aula_base::laboratorio(), tipos_aula_base::claveLaboratorio()},
                {tipos_aula_base::cancha(), tipos_aula_base::claveCancha()},
            };

            for (const auto& tipo : kTiposBase)
            {
                QSqlQuery alta(db);
                alta.prepare(QStringLiteral(
                    "INSERT OR IGNORE INTO TiposAula (nombre, clave) VALUES (:nombre, :clave)"));
                alta.bindValue(QStringLiteral(":nombre"), tipo.nombre);
                alta.bindValue(QStringLiteral(":clave"), tipo.clave);
                if (!alta.exec())
                {
                    qCritical() << "Error al insertar un tipo básico de aula:"
                                << alta.lastError().text();
                    return false;
                }
            }
        }

        // El tipo general no se puede eliminar por ninguna vía (015 RF-3): disparador
        // BEFORE DELETE con la clave y el mensaje del catálogo. `CREATE TRIGGER` no admite
        // parámetros enlazados; el texto se interpola con escapado de comillas.
        {
            const QString claveSql = escaparLiteralSql(tipo_general::clave());
            const QString mensajeSql = escaparLiteralSql(
                tipo_general::mensajeProteccionAlmacenamiento(
                    tipo_general::OperacionProtegida::Borrado));
            const QString sql = QStringLiteral(
                "CREATE TRIGGER IF NOT EXISTS TiposAula_general_no_borrar "
                "BEFORE DELETE ON TiposAula "
                "WHEN OLD.clave = '%1' "
                "BEGIN SELECT RAISE(ABORT, '%2'); END").arg(claveSql, mensajeSql);
            if (!ejecutar(query, sql)) return false;
        }

        // El tipo general tampoco se puede renombrar por ninguna vía (015 RF-4): el
        // disparador cubre los cambios de `nombre` o `clave`, y deja pasar las
        // actualizaciones que no tocan ninguna de las dos (p. ej. la fecha) o que asignan
        // los mismos valores. Mismo escapado y mensaje fijo de la definición única.
        {
            const QString claveSql = escaparLiteralSql(tipo_general::clave());
            const QString mensajeSql = escaparLiteralSql(
                tipo_general::mensajeProteccionAlmacenamiento(
                    tipo_general::OperacionProtegida::Renombrado));
            const QString sql = QStringLiteral(
                "CREATE TRIGGER IF NOT EXISTS TiposAula_general_no_renombrar "
                "BEFORE UPDATE OF nombre, clave ON TiposAula "
                "WHEN OLD.clave = '%1' AND "
                "(NEW.nombre <> OLD.nombre OR NEW.clave <> OLD.clave) "
                "BEGIN SELECT RAISE(ABORT, '%2'); END").arg(claveSql, mensajeSql);
            if (!ejecutar(query, sql)) return false;
        }

        // ── Aulas ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Aulas ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "nombre TEXT NOT NULL,"
            "capacidad INTEGER NOT NULL CHECK(capacidad > 0),"
            "edificio TEXT,"
            "piso TEXT,"
            "id_tipo_aula INTEGER NOT NULL REFERENCES TiposAula(id),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── Profesores ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Profesores ("
            "id TEXT PRIMARY KEY,"
            "nombre TEXT NOT NULL UNIQUE,"
            "email TEXT NOT NULL UNIQUE,"
            "telefono TEXT,"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── Materias ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Materias ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "nombre TEXT NOT NULL,"
            "requisitos TEXT,"
            "id_tipo_aula INTEGER NOT NULL REFERENCES TiposAula(id),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── Profesor-Materia (N:M con ámbito de plan) ──
        // `codigo_PlanEstudio` vacío = la materia se puede impartir en cualquier plan;
        // un código concreto limita la cualificación a ese plan. No se declara FK
        // porque la cadena vacía no es un código de plan; el servicio valida el código.
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Profesor_Materia ("
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
            "codigo_PlanEstudio TEXT NOT NULL DEFAULT '',"
            "PRIMARY KEY (id_Profesor, id_Materia, codigo_PlanEstudio)"
            ")"
        )) return false;

        // Materias en las que el docente puede actuar como suplente. Antes era una
        // tabla auxiliar creada bajo demanda; desde v9 forma parte del esquema.
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Profesor_Materia_Suplente ("
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
            "codigo_PlanEstudio TEXT NOT NULL DEFAULT '',"
            "PRIMARY KEY (id_Profesor, id_Materia, codigo_PlanEstudio)"
            ")"
        )) return false;

        // ── Disponibilidad_Profesor ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Disponibilidad_Profesor ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "dia TEXT NOT NULL,"
            "hora_inicio TEXT NOT NULL,"
            "hora_fin TEXT NOT NULL,"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── Preferencia_Profesor (preferencias horarias del docente) ──
        // Replica el modelo de la disponibilidad (`dia` y horas como texto `HH:mm`) y
        // añade el sentido.
        //
        // PRECONDICIÓN de `CHECK(hora_inicio < hora_fin)`: las horas se guardan SIEMPRE como
        // `HH:mm` de 24 h y cero-rellenadas («08:00», nunca «8:00»); solo con ese formato el
        // orden lexicográfico coincide con el temporal (`08:00 < 10:00`). El `CHECK` es una
        // barrera contra escrituras directas, **no un parser**: «9:00–10:30» (válido) se
        // rechazaría y «10:00–9:30» (inválido) pasaría. El formato lo exige la validación de
        // negocio (`franja_horaria::errorDeFranja`). El `UNIQUE` frena el duplicado exacto;
        // los solapes los valida el servicio (RF-2).
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Preferencia_Profesor ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "dia TEXT NOT NULL CHECK(dia IN ('0','1','2','3','4','5','6')),"
            "hora_inicio TEXT NOT NULL,"
            "hora_fin TEXT NOT NULL,"
            "sentido TEXT NOT NULL CHECK(sentido IN ('preferida','evitada')),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "CHECK(hora_inicio < hora_fin),"
            "UNIQUE(id_Profesor, dia, hora_inicio, hora_fin, sentido)"
            ")"
        )) return false;

        // ── PlanEstudio ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS PlanEstudio ("
            "codigo TEXT PRIMARY KEY,"
            "nombre TEXT NOT NULL,"
            "descripcion TEXT,"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── PlanEstudio-Materia (N:M con curso + horas) ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS PlanEstudio_Materia ("
            "codigo_PlanEstudio TEXT NOT NULL REFERENCES PlanEstudio(codigo),"
            "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
            "curso INTEGER NOT NULL CHECK(curso > 0),"
            "horas INTEGER NOT NULL CHECK(horas > 0),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "PRIMARY KEY (codigo_PlanEstudio, id_Materia, curso)"
            ")"
        )) return false;

        // ── Turnos ──
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Turnos ("
            "nombre TEXT PRIMARY KEY,"
            "inicio TEXT NOT NULL,"
            "fin TEXT NOT NULL,"
            "slots INTEGER NOT NULL CHECK(slots > 0),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        // ── Eventos (recesos, actos cívicos y sucesos del turno) ──
        // Identidad propia (`id`) y orden persistente dentro de la posición; varios
        // eventos caben tras la misma franja. La posición 0 es «antes de la primera
        // franja» (acto cívico de entrada); 1..N, «después de esa franja». Las horas
        // son un par opcional: o ambas o ninguna (NULL), nunca cadena vacía.
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Eventos ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "nombre TEXT NOT NULL CHECK(length(trim(nombre)) > 0),"
            "turno TEXT NOT NULL REFERENCES Turnos(nombre),"
            "despues_de_slot INTEGER NOT NULL CHECK(despues_de_slot >= 0),"
            "orden INTEGER NOT NULL CHECK(orden >= 1),"
            "duracion INTEGER NOT NULL CHECK(duracion > 0),"
            "inicio TEXT,"
            "fin TEXT,"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "CHECK((inicio IS NULL) = (fin IS NULL)),"
            "UNIQUE(turno, despues_de_slot, orden)"
            ")"
        )) return false;

        // ── ConfiguracionHoraria (configuración global de la hora académica) ──
        // Una sola fila (`CHECK(id = 1)`) con la duración en minutos; el rango
        // 30–90 es la última barrera para escrituras directas (la validación de
        // negocio es la de `duracion_horaria`). La creación deja el valor por
        // defecto de 35 minutos (spec 011, RF-1 y RF-2).
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS ConfiguracionHoraria ("
            "id INTEGER PRIMARY KEY CHECK(id = 1),"
            "duracion_minutos INTEGER NOT NULL CHECK(duracion_minutos BETWEEN 30 AND 90),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP"
            ")"
        )) return false;

        if (!ejecutar(query,
            "INSERT OR IGNORE INTO ConfiguracionHoraria (id, duracion_minutos) VALUES (1, 35)"
        )) return false;

        // ── Cursos ──
        // Identidad (anio, seccion) unica en todo el sistema; `aula` es una
        // referencia opcional a Aulas(id). No existe `Curso_Materia`: las materias
        // del curso se derivan de su plan (spec 005).
        if (!ejecutar(query,
            "CREATE TABLE IF NOT EXISTS Cursos ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "anio INTEGER NOT NULL CHECK(anio >= 1),"
            "seccion TEXT NOT NULL CHECK(length(seccion) = 1),"
            "turno TEXT REFERENCES Turnos(nombre),"
            "aula INTEGER REFERENCES Aulas(id),"
            "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
            "UNIQUE(anio, seccion)"
            ")"
        )) return false;

        return true;
}
}

bool Migracion::migrarV8aV9(QSqlDatabase& db)
{
    QSqlQuery query(db);

    // ── Profesor_Materia: nueva PK (profesor, materia, plan) ──
    if (!ejecutar(query, "DROP TABLE IF EXISTS Profesor_Materia_v9")) return false;
    if (!ejecutar(query,
        "CREATE TABLE Profesor_Materia_v9 ("
        "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
        "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
        "codigo_PlanEstudio TEXT NOT NULL DEFAULT '',"
        "PRIMARY KEY (id_Profesor, id_Materia, codigo_PlanEstudio)"
        ")")) return false;

    if (!ejecutar(query,
        "INSERT INTO Profesor_Materia_v9 (id_Profesor, id_Materia, codigo_PlanEstudio) "
        "SELECT id_Profesor, id_Materia, '' FROM Profesor_Materia")) return false;

    if (!ejecutar(query, "DROP TABLE Profesor_Materia")) return false;
    if (!ejecutar(query,
        "ALTER TABLE Profesor_Materia_v9 RENAME TO Profesor_Materia")) return false;

    // ── Profesor_Materia_Suplente: puede existir (tabla auxiliar v8) o no ──
    bool existeSuplente = false;
    {
        QSqlQuery existe(db);
        existe.prepare(QStringLiteral(
            "SELECT 1 FROM sqlite_master WHERE type = 'table' "
            "AND name = 'Profesor_Materia_Suplente'"));
        if (!existe.exec()) return false;
        existeSuplente = existe.next();
    }

    if (existeSuplente)
    {
        if (!ejecutar(query, "DROP TABLE IF EXISTS Profesor_Materia_Suplente_v9")) return false;
        if (!ejecutar(query,
            "CREATE TABLE Profesor_Materia_Suplente_v9 ("
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
            "codigo_PlanEstudio TEXT NOT NULL DEFAULT '',"
            "PRIMARY KEY (id_Profesor, id_Materia, codigo_PlanEstudio)"
            ")")) return false;

        if (!ejecutar(query,
            "INSERT INTO Profesor_Materia_Suplente_v9 "
            "(id_Profesor, id_Materia, codigo_PlanEstudio) "
            "SELECT id_Profesor, id_Materia, '' FROM Profesor_Materia_Suplente")) return false;

        if (!ejecutar(query, "DROP TABLE Profesor_Materia_Suplente")) return false;
        if (!ejecutar(query,
            "ALTER TABLE Profesor_Materia_Suplente_v9 "
            "RENAME TO Profesor_Materia_Suplente")) return false;
    }
    else
    {
        if (!ejecutar(query,
            "CREATE TABLE Profesor_Materia_Suplente ("
            "id_Profesor TEXT NOT NULL REFERENCES Profesores(id),"
            "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
            "codigo_PlanEstudio TEXT NOT NULL DEFAULT '',"
            "PRIMARY KEY (id_Profesor, id_Materia, codigo_PlanEstudio)"
            ")")) return false;
    }

    return true;
}

bool Migracion::migrarV9aV10(QSqlDatabase& db)
{
    QSqlQuery query(db);

    if (!ejecutar(query, "DROP TABLE IF EXISTS PlanEstudio_Materia_v10")) return false;
    if (!ejecutar(query,
        "CREATE TABLE PlanEstudio_Materia_v10 ("
        "codigo_PlanEstudio TEXT NOT NULL REFERENCES PlanEstudio(codigo),"
        "id_Materia INTEGER NOT NULL REFERENCES Materias(id),"
        "curso INTEGER NOT NULL CHECK(curso > 0),"
        "horas INTEGER NOT NULL CHECK(horas > 0),"
        "fecha_creacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "fecha_modificacion TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "PRIMARY KEY (codigo_PlanEstudio, id_Materia, curso)"
        ")")) return false;

    const QString cursos =
        QStringLiteral("(SELECT 1 AS curso UNION ALL SELECT 2 UNION ALL "
                       "SELECT 3 UNION ALL SELECT 4 UNION ALL SELECT 5)");

    // Planes antiguos en modo global: todas sus filas están en curso 1. Se
    // expanden a 1.º–5.º con las mismas horas, que era el comportamiento previo.
    if (!ejecutar(query,
        QStringLiteral(
            "INSERT INTO PlanEstudio_Materia_v10 "
            "(codigo_PlanEstudio, id_Materia, curso, horas, fecha_creacion, "
            " fecha_modificacion) "
            "SELECT pm.codigo_PlanEstudio, pm.id_Materia, y.curso, pm.horas, "
            "       pm.fecha_creacion, pm.fecha_modificacion "
            "FROM PlanEstudio_Materia pm "
            "CROSS JOIN %1 y "
            "WHERE NOT EXISTS ("
            "  SELECT 1 FROM PlanEstudio_Materia x "
            "  WHERE x.codigo_PlanEstudio = pm.codigo_PlanEstudio AND x.curso <> 1"
            ")").arg(cursos))) return false;

    // Planes con distribución por años: se copian literalmente.
    if (!ejecutar(query,
        "INSERT INTO PlanEstudio_Materia_v10 "
        "(codigo_PlanEstudio, id_Materia, curso, horas, fecha_creacion, "
        " fecha_modificacion) "
        "SELECT pm.codigo_PlanEstudio, pm.id_Materia, pm.curso, pm.horas, "
        "       pm.fecha_creacion, pm.fecha_modificacion "
        "FROM PlanEstudio_Materia pm "
        "WHERE EXISTS ("
        "  SELECT 1 FROM PlanEstudio_Materia x "
        "  WHERE x.codigo_PlanEstudio = pm.codigo_PlanEstudio AND x.curso <> 1"
        ")")) return false;

    if (!ejecutar(query, "DROP TABLE PlanEstudio_Materia")) return false;
    if (!ejecutar(query,
        "ALTER TABLE PlanEstudio_Materia_v10 RENAME TO PlanEstudio_Materia")) return false;

    return true;
}

bool Migracion::migrarV10aV11(QSqlDatabase& db)
{
    QSqlQuery query(db);

    // Las comprobaciones de FK se aplazan al commit: se actualizan primero las
    // tablas hijas y después la clave del docente (o al revés), y solo al final
    // deben cuadrar todas las referencias.
    if (!ejecutar(query, QStringLiteral("PRAGMA defer_foreign_keys = ON")))
        return false;

    const QRegularExpression corta(QStringLiteral("^[0-9]{1,5}$"));

    QVector<QPair<QString, QString>> cambios;
    QSet<QString> destinos;

    if (!query.exec(QStringLiteral("SELECT id FROM Profesores")))
    {
        qCritical() << "Error al leer las cédulas a normalizar:" << query.lastError().text();
        return false;
    }

    while (query.next())
    {
        const QString id = query.value(0).toString();
        if (!corta.match(id).hasMatch())
            continue; // ya tiene 6–9 dígitos o es un identificador no numérico

        bool soloCeros = true;
        for (const QChar c : id)
        {
            if (c != QLatin1Char('0'))
            {
                soloCeros = false;
                break;
            }
        }
        if (soloCeros)
        {
            // Una cédula «0» no se puede convertir en una válida sin inventar
            // un número; se conserva y se avisa para no bloquear la apertura.
            qWarning() << "La cédula" << id << "es todo ceros; no se normaliza.";
            continue;
        }

        const QString nuevo = id.rightJustified(8, QLatin1Char('0'));
        if (nuevo == id)
            continue;

        if (destinos.contains(nuevo))
        {
            qCritical() << "Dos cédulas distintas se normalizan al mismo valor:"
                        << nuevo;
            return false;
        }

        QSqlQuery existente(db);
        existente.prepare(QStringLiteral("SELECT 1 FROM Profesores WHERE id = :id"));
        existente.bindValue(QStringLiteral(":id"), nuevo);
        if (!existente.exec())
        {
            qCritical() << "Error al comprobar la cédula normalizada:"
                        << existente.lastError().text();
            return false;
        }
        if (existente.next())
        {
            qCritical() << "No se puede normalizar la cédula" << id
                        << "porque ya existe" << nuevo;
            return false;
        }

        destinos.insert(nuevo);
        cambios.append({id, nuevo});
    }

    const char* const tablasHijas[] = {
        "Disponibilidad_Profesor",
        "Preferencia_Profesor",
        "Profesor_Materia",
        "Profesor_Materia_Suplente",
    };

    for (const auto& cambio : cambios)
    {
        for (const char* tabla : tablasHijas)
        {
            QSqlQuery actualizar(db);
            actualizar.prepare(QStringLiteral(
                "UPDATE %1 SET id_Profesor = :nuevo WHERE id_Profesor = :viejo")
                    .arg(QString::fromLatin1(tabla)));
            actualizar.bindValue(QStringLiteral(":nuevo"), cambio.second);
            actualizar.bindValue(QStringLiteral(":viejo"), cambio.first);
            if (!actualizar.exec())
            {
                qCritical() << "Error al actualizar" << tabla
                            << "durante la normalización de cédulas:"
                            << actualizar.lastError().text();
                return false;
            }
        }

        QSqlQuery actualizarProfesor(db);
        actualizarProfesor.prepare(
            QStringLiteral("UPDATE Profesores SET id = :nuevo WHERE id = :viejo"));
        actualizarProfesor.bindValue(QStringLiteral(":nuevo"), cambio.second);
        actualizarProfesor.bindValue(QStringLiteral(":viejo"), cambio.first);
        if (!actualizarProfesor.exec())
        {
            qCritical() << "Error al normalizar la cédula" << cambio.first << ":"
                        << actualizarProfesor.lastError().text();
            return false;
        }
    }

    return true;
}

bool Migracion::aplicarPaso(QSqlDatabase& db)
{
    return aplicar(db);
}
