#pragma once

#include <QString>

#include "common/tipo_general.hpp"

/// Tipos de aula que el centro da por sentados (spec 018 y catálogo base).
///
/// El tipo general vive en `tipo_general` (es el que exige el aula de referencia);
/// aquí solo se declaran los otros dos tipos básicos para no repetir sus literales
/// en el seed, la migración o la interfaz. La clave se deriva siempre con el
/// algoritmo único de `tipo_general::claveNormalizada`.
namespace tipos_aula_base
{
    /// Nombre visible convenido del tipo de la cancha.
    inline QString cancha() { return QStringLiteral("Cancha"); }

    /// Clave almacenada del tipo de la cancha.
    inline QString claveCancha() { return tipo_general::claveNormalizada(cancha()); }

    /// Nombre visible convenido del tipo de laboratorio.
    inline QString laboratorio() { return QStringLiteral("Laboratorio"); }

    /// Clave almacenada del tipo de laboratorio.
    inline QString claveLaboratorio()
    {
        return tipo_general::claveNormalizada(laboratorio());
    }
} // namespace tipos_aula_base
