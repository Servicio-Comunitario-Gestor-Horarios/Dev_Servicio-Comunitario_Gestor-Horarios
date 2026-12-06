#pragma once

#include <QSqlDatabase>
#include <QString>

#include <functional>

#include "backend/database/version_esquema.hpp"

/// Orquesta la apertura de la base de datos local (RF-6).
///
/// Si el archivo no existe se crea entero. Si existe y su versión es la actual,
/// se verifica el catálogo y se abre. Si su versión es la inmediatamente anterior
/// migrable, se crea un respaldo obligatorio y se migra conservando los datos.
/// Cualquier otra versión es un **fallo de esquema**: no se toca la base.
/// La conexión se abre y cierra dentro de esta unidad con un nombre único.
namespace AperturaBaseDatos
{
    /// Desenlace de intentar abrir la base de datos.
    enum class Estado
    {
        OkCreada,       ///< No existía: se creó con el esquema único.
        OkAbierta,      ///< Existía con versión y catálogo esperados: se abrió sin tocar.
        OkMigrada,      ///< Existía en la versión migrable: se respaldó y migró.
        FalloRespaldo,  ///< No se pudo respaldar antes de migrar; no se tocó la base.
        FalloEsquema,   ///< Versión o catálogo no corresponden al esquema esperado.
        FalloApertura   ///< No se pudo abrir la base o crear el esquema.
    };

    /// Resultado de la apertura, con detalle legible.
    struct Resultado
    {
        Estado  estado = Estado::FalloApertura;
        QString detalle;

        /// Indica si la apertura terminó con la base operativa.
        bool ok() const
        {
            return estado == Estado::OkCreada || estado == Estado::OkAbierta
                || estado == Estado::OkMigrada;
        }

        /// Ruta del respaldo creado antes de una migración (vacía si no hubo).
        QString rutaRespaldo;
    };

    /// Dependencias inyectables de la apertura (tests). Vacías = valores de producción
    /// (`VersionEsquema::crearEsquema`, `VersionEsquema::migrarEsquema`,
    /// `Respaldo::crearRespaldo` y `VersionEsquema::esquemaEsperado`).
    struct Opciones
    {
        int versionEsperada = VersionEsquema::VERSION_ESQUEMA_ACTUAL;
        int versionMigrable = VersionEsquema::VERSION_ESQUEMA_MIGRABLE;
        std::function<bool(QSqlDatabase&)> crear;
        std::function<bool(QSqlDatabase&, int)> migrar;
        std::function<bool(QSqlDatabase&, const QString&, QString*)> respaldar;
        std::function<bool(QSqlDatabase&)> verificar;
    };

    /// Abre la base de datos en `ruta` con los valores de producción.
    Resultado abrir(const QString& ruta);

    /// Abre la base de datos en `ruta` con dependencias inyectables (tests).
    Resultado abrir(const QString& ruta, const Opciones& opciones);
}
