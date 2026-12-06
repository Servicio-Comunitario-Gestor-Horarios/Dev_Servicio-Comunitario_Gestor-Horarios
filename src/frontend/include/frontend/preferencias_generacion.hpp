#pragma once

/**
 * @file preferencias_generacion.hpp
 * @brief Preferencias de generación compartidas entre Configuración y la vista
 *        de generación.
 *
 * En el país del centro los liceos regulares llegan hasta 5to año y los
 * técnicos hasta 6to. El máximo se elige en Configuración → Avanzado y se
 * guarda en QSettings para que el diálogo de años y secciones solo permita
 * crear cursos dentro de ese rango.
 */

#include <QSettings>
#include <QString>
#include <QVector>
#include <QtGlobal>

namespace PreferenciasGeneracion {

inline constexpr int kMaxAniosDefecto = 5;
inline constexpr int kMaxAniosMinimo = 5;
inline constexpr int kMaxAniosMaximo = 6;

inline const char* kClaveMaxAnios = "generacion/maxAnios";

/// Días planificados: conteo contiguo desde lunes. Nunca se ofrece domingo, así
/// que el máximo es 6 (Lunes–Sábado) y un valor heredado 7 se normaliza a 6.
inline constexpr int kDiasDefecto = 5;
inline constexpr int kDiasMinimo = 1;
inline constexpr int kDiasMaximo = 6;

inline const char* kClaveDias = "generacion/dias";

/// Acota el conteo de días al rango Lunes–Sábado.
inline int normalizarDias(int dias)
{
    return qBound(kDiasMinimo, dias, kDiasMaximo);
}

/// Conteo contiguo desde lunes (1..6) a partir de los días marcados. Devuelve
/// 0 si lunes no está marcado o si hay un hueco antes del último día marcado.
inline int diasContiguos(const QVector<int>& marcados)
{
    int contiguos = 0;
    while (contiguos < kDiasMaximo && marcados.contains(contiguos + 1))
        ++contiguos;
    return contiguos;
}

/// Días planificados configurados, siempre dentro del rango válido.
inline int dias()
{
    const QSettings settings(QStringLiteral("LiceoRobertSerra"),
                             QStringLiteral("GestorHorarios"));
    return normalizarDias(
        settings.value(QLatin1String(kClaveDias), kDiasDefecto).toInt());
}

/// Guarda los días planificados, acotándolos al rango permitido.
inline void guardarDias(int valor)
{
    QSettings settings(QStringLiteral("LiceoRobertSerra"),
                       QStringLiteral("GestorHorarios"));
    settings.setValue(QLatin1String(kClaveDias), normalizarDias(valor));
}

/// Máximo de años configurado (5 o 6), siempre dentro del rango válido.
inline int maxAnios()
{
    const QSettings settings(QStringLiteral("LiceoRobertSerra"),
                             QStringLiteral("GestorHorarios"));
    return qBound(kMaxAniosMinimo,
                  settings.value(QLatin1String(kClaveMaxAnios), kMaxAniosDefecto).toInt(),
                  kMaxAniosMaximo);
}

/// Guarda el máximo de años, acotándolo al rango permitido.
inline void guardarMaxAnios(int valor)
{
    QSettings settings(QStringLiteral("LiceoRobertSerra"),
                       QStringLiteral("GestorHorarios"));
    settings.setValue(QLatin1String(kClaveMaxAnios),
                      qBound(kMaxAniosMinimo, valor, kMaxAniosMaximo));
}

} // namespace PreferenciasGeneracion
