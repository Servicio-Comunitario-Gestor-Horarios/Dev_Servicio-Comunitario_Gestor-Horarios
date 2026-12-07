#pragma once

/**
 * @file preferencias_docente_ui.hpp
 * @brief Preferencias del docente para la generación (turno, plan y año).
 *
 * Datos **de configuración del generador**, no de dominio: el contrato 2.0 los
 * lleva en el preset del docente (`turno`, `plan`, `anios`). La interfaz los
 * captura en el formulario del docente y los conserva en `QSettings` para
 * precargar la tabla de docentes de «Generación de horario».
 *
 * La organización/aplicación de `QSettings` se puede cambiar (los tests lo
 * aíslan en un espacio propio) para no tocar la configuración real.
 */

#include <QSettings>
#include <QString>
#include <QStringList>

namespace PreferenciasDocenteUI {

struct Preferencia {
    QString turno;   ///< "" = sin preferencia.
    QString plan;    ///< "" = sin preferencia.
    int anio = 0;    ///< 0 = sin preferencia.
};

struct Organizacion {
    QString nombre = QStringLiteral("LiceoRobertSerra");
    QString aplicacion = QStringLiteral("GestorHorarios");
};

inline Organizacion& organizacion()
{
    static Organizacion actual;
    return actual;
}

/// Cambia el espacio de `QSettings` (útil para aislar pruebas).
inline void usarOrganizacion(const QString& nombre, const QString& aplicacion)
{
    organizacion().nombre = nombre;
    organizacion().aplicacion = aplicacion;
}

inline QString clave(const QString& idDocente, const QString& campo)
{
    return QStringLiteral("docentes/%1/%2").arg(idDocente, campo);
}

/// Candidatos de la clave antigua de una cédula normalizada con ceros a la
/// izquierda: `00000001` → `1`, `01`, `001`, `0001`. Sirve para recuperar las
/// preferencias guardadas antes de la migración v11.
inline QStringList candidatosHeredados(const QString& idDocente)
{
    if (idDocente.size() < 6 || !idDocente.startsWith(QLatin1Char('0')))
        return {};

    int inicio = 0;
    while (inicio < idDocente.size() - 1 && idDocente.at(inicio) == QLatin1Char('0'))
        ++inicio;

    const QString significativo = idDocente.mid(inicio);
    if (significativo.isEmpty() || significativo.size() > 5)
        return {};

    QStringList candidatos;
    for (int ancho = significativo.size(); ancho <= 5; ++ancho)
        candidatos << significativo.rightJustified(ancho, QLatin1Char('0'));
    return candidatos;
}

inline bool tienePreferencias(const QSettings& settings, const QString& idDocente)
{
    return settings.contains(clave(idDocente, QStringLiteral("turno")))
        || settings.contains(clave(idDocente, QStringLiteral("plan")))
        || settings.contains(clave(idDocente, QStringLiteral("anio")));
}

inline Preferencia leerDe(const QSettings& settings, const QString& idDocente)
{
    Preferencia p;
    p.turno = settings.value(clave(idDocente, QStringLiteral("turno"))).toString();
    p.plan = settings.value(clave(idDocente, QStringLiteral("plan"))).toString();
    p.anio = settings.value(clave(idDocente, QStringLiteral("anio")), 0).toInt();
    if (p.anio < 0)
        p.anio = 0;
    return p;
}

inline Preferencia leer(const QString& idDocente)
{
    Preferencia p;
    if (idDocente.isEmpty())
        return p;

    QSettings settings(organizacion().nombre, organizacion().aplicacion);
    if (tienePreferencias(settings, idDocente))
        return leerDe(settings, idDocente);

    // Compatibilidad con la clave anterior a la normalización de cédulas.
    for (const QString& heredado : candidatosHeredados(idDocente)) {
        if (!tienePreferencias(settings, heredado))
            continue;
        p = leerDe(settings, heredado);
        settings.setValue(clave(idDocente, QStringLiteral("turno")), p.turno);
        settings.setValue(clave(idDocente, QStringLiteral("plan")), p.plan);
        settings.setValue(clave(idDocente, QStringLiteral("anio")), p.anio);
        settings.remove(QStringLiteral("docentes/%1").arg(heredado));
        settings.sync();
        break;
    }
    return p;
}

inline void guardar(const QString& idDocente, const Preferencia& p)
{
    if (idDocente.isEmpty())
        return;
    QSettings settings(organizacion().nombre, organizacion().aplicacion);
    settings.setValue(clave(idDocente, QStringLiteral("turno")), p.turno);
    settings.setValue(clave(idDocente, QStringLiteral("plan")), p.plan);
    settings.setValue(clave(idDocente, QStringLiteral("anio")), p.anio);
}

inline void eliminar(const QString& idDocente)
{
    if (idDocente.isEmpty())
        return;
    QSettings settings(organizacion().nombre, organizacion().aplicacion);
    settings.remove(QStringLiteral("docentes/%1").arg(idDocente));
    for (const QString& heredado : candidatosHeredados(idDocente))
        settings.remove(QStringLiteral("docentes/%1").arg(heredado));
}

inline void limpiar()
{
    QSettings settings(organizacion().nombre, organizacion().aplicacion);
    settings.clear();
}

} // namespace PreferenciasDocenteUI
