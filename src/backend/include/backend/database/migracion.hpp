#pragma once

#include <QSqlDatabase>

namespace Migracion
{
    /// Crea **de una sola vez** el catálogo completo del esquema único.
    ///
    /// No hay pasos versionados ni parámetro de versión: la base se crea entera.
    /// Retorna false si alguna sentencia falla. No gestiona transacciones: la
    /// transacción la abre y cierra `VersionEsquema::crearEsquema`.
    bool aplicarPaso(QSqlDatabase& db);

    /// Migra el esquema v8 al v9 conservando los datos.
    ///
    /// Añade `codigo_PlanEstudio` a `Profesor_Materia` y `Profesor_Materia_Suplente`
    /// reconstruyendo sus claves primarias. Las asignaciones existentes se copian con
    /// `codigo_PlanEstudio = ''` («cualquier plan»), de modo que el comportamiento
    /// actual no cambia. No gestiona transacciones ni `PRAGMA foreign_keys`: eso lo
    /// hace `VersionEsquema::migrarEsquema`/`AperturaBaseDatos`.
    bool migrarV8aV9(QSqlDatabase& db);
}
