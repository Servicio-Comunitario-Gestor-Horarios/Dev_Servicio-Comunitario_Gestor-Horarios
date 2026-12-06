#pragma once

/**
 * @file rejilla_docente.hpp
 * @brief Filas de la rejilla de disponibilidad/preferencias de docentes.
 *
 * La rejilla comparte la semántica temporal del turno: las franjas duran D
 * minutos y los eventos del turno (receso, acto cívico…) desplazan las franjas
 * siguientes. La posición 0 es el evento de entrada, antes de la primera franja.
 *
 * Función pura: no toca widgets ni la base de datos.
 */

#include <QSet>
#include <QString>
#include <QTime>
#include <QVector>

#include <algorithm>

#include "backend/services/ServicioTurnosEventos.hpp"

namespace RejillaDocente
{

/// Una fila de la rejilla: una franja académica o un evento del turno.
struct Fila
{
    bool receso = false;
    QString turno;
    int slot = -1;          ///< Franja 0-based; -1 en eventos.
    QTime inicioSlot;       ///< Hora real de inicio del bloque.
    QTime finSlot;          ///< Hora real de fin del bloque.
    QString etiqueta;       ///< Texto de la cabecera de fila.
};

namespace detalle
{
/// Eventos ordenados por (posición, orden, id), como en el resto del editor.
inline QVector<EventoDTO> eventosOrdenados(const QVector<EventoDTO>& eventos)
{
    QVector<EventoDTO> ordenados = eventos;
    std::stable_sort(ordenados.begin(), ordenados.end(),
                     [](const EventoDTO& a, const EventoDTO& b) {
                         if (a.despuesDeSlot != b.despuesDeSlot)
                             return a.despuesDeSlot < b.despuesDeSlot;
                         if (a.orden != b.orden)
                             return a.orden < b.orden;
                         return a.id < b.id;
                     });
    return ordenados;
}

inline QString rango(const QTime& inicio, const QTime& fin)
{
    return QStringLiteral("%1 - %2")
        .arg(inicio.toString(QStringLiteral("HH:mm")),
             fin.toString(QStringLiteral("HH:mm")));
}
} // namespace detalle

/// Construye las filas de la rejilla para `turnos` con franjas de `duracionMinutos`.
///
/// Incluye los eventos de posición 0 antes de la primera franja y los eventos
/// posteriores a cada franja. Las horas son reales: cada evento desplaza el
/// cursor de las franjas siguientes.
inline QVector<Fila> filas(const QVector<TurnoDTO>& turnos, int duracionMinutos)
{
    QVector<Fila> filas;
    if (duracionMinutos <= 0)
        return filas;

    QVector<TurnoDTO> ordenados = turnos;
    std::stable_sort(ordenados.begin(), ordenados.end(),
                     [](const TurnoDTO& a, const TurnoDTO& b) {
                         if (a.inicio == b.inicio)
                             return a.nombre < b.nombre;
                         return a.inicio < b.inicio;
                     });

    QSet<QString> bloquesVistos;

    for (const TurnoDTO& turno : ordenados)
    {
        if (!turno.inicio.isValid() || turno.numSlots <= 0)
            continue;

        const QVector<EventoDTO> eventos = detalle::eventosOrdenados(turno.eventos);

        QTime cursor = turno.inicio;

        const auto agregarEvento = [&](const EventoDTO& evento) {
            if (evento.duracion <= 0)
                return;

            Fila fila;
            fila.receso = true;
            fila.turno = turno.nombre;
            fila.slot = -1;
            fila.inicioSlot = cursor;
            fila.finSlot = cursor.addSecs(evento.duracion * 60);
            const QString nombre = evento.nombre.isEmpty() ? QStringLiteral("Evento")
                                                           : evento.nombre;
            fila.etiqueta = QStringLiteral("%1  %2")
                                .arg(nombre, detalle::rango(fila.inicioSlot,
                                                            fila.finSlot));
            filas.append(fila);
            cursor = fila.finSlot;
        };

        // Evento de entrada: antes de la primera franja.
        for (const EventoDTO& evento : eventos)
            if (evento.despuesDeSlot == 0)
                agregarEvento(evento);

        for (int slot = 0; slot < turno.numSlots; ++slot)
        {
            Fila fila;
            fila.receso = false;
            fila.turno = turno.nombre;
            fila.slot = slot;
            fila.inicioSlot = cursor;
            fila.finSlot = cursor.addSecs(duracionMinutos * 60);
            fila.etiqueta = detalle::rango(fila.inicioSlot, fila.finSlot);

            const QString clave = fila.inicioSlot.toString(QStringLiteral("HH:mm"))
                                  + QLatin1Char('|')
                                  + fila.finSlot.toString(QStringLiteral("HH:mm"));
            if (!bloquesVistos.contains(clave))
            {
                bloquesVistos.insert(clave);
                filas.append(fila);
            }

            cursor = fila.finSlot;

            for (const EventoDTO& evento : eventos)
                if (evento.despuesDeSlot == slot + 1)
                    agregarEvento(evento);
        }
    }

    return filas;
}

} // namespace RejillaDocente
