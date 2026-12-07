#pragma once

#include <QSqlDatabase>
#include <QString>

/// Versión del esquema y creación del esquema único (RF-6).
///
/// La versión de esquema se guarda en `PRAGMA user_version` de SQLite. **No hay
/// migración por versión**: la base se crea entera y cualquier versión distinta a
/// la esperada se trata como fallo de apertura (no se migra ni se borran datos).
namespace VersionEsquema
{
    /// Versión de esquema que espera esta compilación de la aplicación (marca única).
    ///
    /// v11: normaliza las cédulas docentes numéricas de 1–5 dígitos a 8 con ceros
    /// a la izquierda y actualiza todas sus referencias. El DDL no cambia.
    /// v10: `PlanEstudio_Materia` identifica la carga por `(plan, materia, curso)`,
    /// lo que permite horas distintas de la misma materia en años distintos. Los
    /// planes globales antiguos se expanden a 1.º–5.º al migrar.
    /// v9: la cualificación docente-materia puede limitarse a un plan
    /// (`Profesor_Materia.codigo_PlanEstudio` y `Profesor_Materia_Suplente`); la
    /// migración desde v8 conserva las asignaciones existentes como «cualquier plan».
    /// v8: los tres tipos básicos de aula (general, laboratorio y cancha) se crean
    /// con la base, no con el seed, para que estén siempre disponibles.
    /// v7: los eventos admiten la posición 0 («antes de la primera franja», acto
    /// cívico de entrada); el `CHECK` de `Eventos.despues_de_slot` pasa a `>= 0`.
    /// v6: el tipo general de aula existe en toda base nueva y está protegido (015: fila,
    /// índice único y dos disparadores; la guardia lo comprueba junto a tablas y columnas).
    /// v5: preferencias horarias del docente (`Preferencia_Profesor`: día 0–6, rango e
    /// inicio anterior al fin, sentido «preferida»/«evitada» y duplicado exacto único)
    /// (spec 012).
    /// v4: configuración global de la hora académica (`ConfiguracionHoraria`, una
    /// sola fila, 35 minutos por defecto y rango 30–90) (spec 011).
    /// v3: catálogo de tipos de aula con clave normalizada, referencia de tipo
    /// obligatoria en aulas y materias, y eventos del turno con identidad y orden
    /// (se retira el registro de recesos).
    constexpr int VERSION_ESQUEMA_ACTUAL = 11;

    /// Versión mínima desde la que existe una migración conservadora.
    constexpr int VERSION_ESQUEMA_MIGRABLE = 8;

    /// Resultado de decidir qué hacer al abrir una base de datos.
    enum class EstadoApertura
    {
        Crear,         ///< El archivo no existe: crear el esquema único.
        Abrir,         ///< Versión igual a la esperada: abrir sin tocar.
        Migrar,        ///< Versión migrable: respaldar y aplicar la migración.
        FalloEsquema   ///< Cualquier otra versión (ausente, anterior o posterior).
    };

    /// Decide la apertura de forma determinista, sin E/S.
    /// `versionArchivo <= 0` representa una versión ausente/no interpretable.
    EstadoApertura decidirApertura(bool existe, int versionArchivo, int versionEsperada,
                                   int versionMigrable = VERSION_ESQUEMA_MIGRABLE);

    /// Migra una base desde `versionOrigen` al esquema actual.
    ///
    /// Admite v8–v10 y aplica los pasos necesarios hasta v11. Abre la
    /// transacción, ejecuta las migraciones, comprueba `PRAGMA foreign_key_check`
    /// y fija `user_version` en la misma transacción. Si algo falla, revierte y
    /// deja la base en su versión original.
    bool migrarEsquema(QSqlDatabase& db, int versionOrigen);

    /// Lee `PRAGMA user_version`. Devuelve -1 si no es legible.
    int leerVersionEsquema(QSqlDatabase& db);

    /// Fija `PRAGMA user_version` al valor indicado.
    bool fijarVersionEsquema(QSqlDatabase& db, int version);

    /// Crea el esquema único entero en **una sola transacción**: aplica el catálogo
    /// completo y fija la marca de versión. Idempotente. Retorna false si falla.
    bool crearEsquema(QSqlDatabase& db);

    /// Comprueba que la base tenga el catálogo del esquema único: tablas y columnas
    /// esperadas, el índice único y los dos disparadores por nombre, la fila del tipo
    /// general según el predicado de validez y **no** tablas retiradas (p. ej.
    /// `Curso_Materia` o el registro de recesos `Recesos`, sustituido por `Eventos`).
    /// La comprobación corre en una transacción de solo lectura (si ya hay una abierta,
    /// usa esa) y no escribe nunca. Si se pasa `motivo`, recibe una explicación legible de
    /// lo que no cuadra (vacía si el catálogo corresponde al esquema esperado).
    bool esquemaEsperado(QSqlDatabase& db, QString* motivo = nullptr);
}
