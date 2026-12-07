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

    /// Migra el esquema v9 al v10 conservando los datos.
    ///
    /// `PlanEstudio_Materia` pasa a PK `(codigo_PlanEstudio, id_Materia, curso)`.
    /// Los planes antiguos con todas sus filas en `curso = 1` (modo global) se
    /// expanden a 1.º–5.º con las mismas horas; los planes con varios cursos se
    /// copian tal cual. No gestiona transacciones ni `PRAGMA foreign_keys`.
    bool migrarV9aV10(QSqlDatabase& db);

    /// Migra el esquema v10 al v11 conservando los datos.
    ///
    /// Normaliza las cédulas numéricas de 1–5 dígitos rellenándolas con ceros a
    /// la izquierda hasta 8 (`1` → `00000001`). Actualiza las referencias en
    /// `Disponibilidad_Profesor`, `Preferencia_Profesor`, `Profesor_Materia` y
    /// `Profesor_Materia_Suplente`. Las cédulas de 6–9 dígitos y las no numéricas
    /// se conservan; una colisión de destino revierte la migración. No gestiona
    /// transacciones ni `PRAGMA foreign_keys`.
    bool migrarV10aV11(QSqlDatabase& db);
}
