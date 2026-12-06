#pragma once

/**
 * @file turno_visual.hpp
 * @brief Modelo puro de la vista previa de un turno y sus eventos.
 *
 * Convierte un `TurnoDTO` y la duración académica `D` en una secuencia de
 * bloques (franjas, eventos y margen) con horas reales y una lista de
 * problemas con severidad. La UI usa esa secuencia para pintar la línea de
 * tiempo y decidir si el turno se puede guardar.
 *
 * No hace E/S ni conoce widgets. Reutiliza las mismas funciones puras que el
 * backend (`errorDeEncaje`, `ventanaDePosicion`, `eventoDentroDeVentana`) para
 * que la vista previa no contradiga la validación del guardado.
 *
 * Los `indiceEvento` se refieren al orden de `eventosOrdenados(turno.eventos)`
 * (posición, orden, id), que es el mismo que usa la tabla del editor.
 */

#include <QMap>
#include <QSet>
#include <QString>
#include <QTime>
#include <QVector>

#include <algorithm>

#include "backend/services/ServicioTurnosEventos.hpp"
#include "backend/services/calculo_eventos.hpp"
#include "backend/services/duracion_horaria.hpp"

namespace TurnoVisual {

enum class Severidad { Ok, Aviso, Error };

enum class TipoBloque { Franja, Evento, Margen };

struct Problema {
    Severidad severidad = Severidad::Ok;
    QString mensaje;
    int indiceEvento = -1;
};

struct Bloque {
    TipoBloque tipo = TipoBloque::Franja;
    QString etiqueta;
    QTime inicio;
    QTime fin;
    QString detalle;
    int indiceEvento = -1;
    Severidad severidad = Severidad::Ok;
};

struct Estado {
    QVector<Bloque> bloques;
    QVector<Problema> problemas;
    int margenMinutos = 0;    ///< >0 = sobra; <0 = falta.
    int deficitMinutos = 0;   ///< min(0, margen) en positivo.
    Severidad severidad = Severidad::Ok;

    bool valido() const { return severidad != Severidad::Error; }
    bool conAvisos() const { return severidad == Severidad::Aviso; }
};

/// Eventos ordenados por posición, orden e id, igual que la tabla del editor.
inline QVector<EventoDTO> eventosOrdenados(QVector<EventoDTO> eventos)
{
    std::stable_sort(eventos.begin(), eventos.end(),
                     [](const EventoDTO& a, const EventoDTO& b) {
                         if (a.despuesDeSlot != b.despuesDeSlot)
                             return a.despuesDeSlot < b.despuesDeSlot;
                         if (a.orden != b.orden)
                             return a.orden < b.orden;
                         return a.id < b.id;
                     });
    return eventos;
}

namespace detalle {

inline QString rango(const QTime& inicio, const QTime& fin)
{
    if (!inicio.isValid() || !fin.isValid())
        return QStringLiteral("—");
    return QStringLiteral("%1–%2")
        .arg(inicio.toString(QStringLiteral("HH:mm")),
             fin.toString(QStringLiteral("HH:mm")));
}

inline QString ventana(const QPair<QTime, QTime>& v)
{
    return rango(v.first, v.second);
}

} // namespace detalle

/// Construye la secuencia visual y los problemas del turno.
inline Estado construir(const TurnoDTO& turno, int duracionMinutos)
{
    Estado estado;

    const auto anotar = [&estado](Severidad severidad, const QString& mensaje,
                                  int indiceEvento = -1) {
        estado.problemas.append(Problema{severidad, mensaje, indiceEvento});
        if (severidad == Severidad::Error)
            estado.severidad = Severidad::Error;
        else if (severidad == Severidad::Aviso && estado.severidad != Severidad::Error)
            estado.severidad = Severidad::Aviso;
    };

    if (turno.nombre.trimmed().isEmpty())
        anotar(Severidad::Error,
               QStringLiteral("El nombre del turno no puede estar vacío."));

    if (!turno.inicio.isValid() || !turno.fin.isValid() || turno.inicio >= turno.fin) {
        anotar(Severidad::Error,
               QStringLiteral("Las horas del turno no forman una ventana válida: "
                              "el inicio debe ser anterior al fin."));
        return estado;
    }

    if (turno.numSlots <= 0) {
        anotar(Severidad::Error,
               QStringLiteral("El turno debe tener al menos una franja."));
        return estado;
    }

    const QString errorRango = duracion_horaria::errorDeRango(duracionMinutos);
    if (!errorRango.isEmpty()) {
        anotar(Severidad::Error, errorRango);
        return estado;
    }

    const QVector<EventoDTO> eventos = eventosOrdenados(turno.eventos);

    QSet<int> eventosConError;
    QSet<int> duplicados;
    QMap<QString, int> clavesOrden;
    for (int i = 0; i < eventos.size(); ++i) {
        const EventoDTO& e = eventos[i];

        if (e.nombre.trimmed().isEmpty()) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento de la posición %1 no tiene nombre.")
                       .arg(e.despuesDeSlot),
                   i);
            eventosConError.insert(i);
        }
        if (e.despuesDeSlot < 0 || e.despuesDeSlot > turno.numSlots) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» está en la posición %2; debe estar "
                                  "entre 0 y %3 (0 = antes de la primera franja).")
                       .arg(e.nombre)
                       .arg(e.despuesDeSlot)
                       .arg(turno.numSlots),
                   i);
            eventosConError.insert(i);
        }
        if (e.duracion <= 0) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» debe durar más de 0 minutos.")
                       .arg(e.nombre),
                   i);
            eventosConError.insert(i);
        }
        if (e.orden < 1) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» debe tener un orden mayor o igual "
                                  "que 1.")
                       .arg(e.nombre),
                   i);
            eventosConError.insert(i);
        }

        const QString clave = QStringLiteral("%1|%2").arg(e.despuesDeSlot).arg(e.orden);
        if (clavesOrden.contains(clave)) {
            duplicados.insert(i);
            duplicados.insert(clavesOrden.value(clave));
        } else {
            clavesOrden.insert(clave, i);
        }

        const bool hayInicio = e.inicio.isValid();
        const bool hayFin = e.fin.isValid();
        if (hayInicio != hayFin) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» debe indicar inicio y fin juntos, "
                                  "o ninguno.")
                       .arg(e.nombre),
                   i);
            eventosConError.insert(i);
        } else if (hayInicio && hayFin) {
            if (e.fin <= e.inicio) {
                anotar(Severidad::Error,
                       QStringLiteral("La hora de fin del evento «%1» debe ser "
                                      "posterior a la de inicio.")
                           .arg(e.nombre),
                       i);
                eventosConError.insert(i);
            } else {
                const int minutos = e.inicio.secsTo(e.fin) / 60;
                if (minutos != e.duracion) {
                    anotar(Severidad::Error,
                           QStringLiteral("La duración del evento «%1» (%2 min) no "
                                          "coincide con sus horas (%3 min).")
                               .arg(e.nombre)
                               .arg(e.duracion)
                               .arg(minutos),
                           i);
                    eventosConError.insert(i);
                }
            }
        }
    }

    for (int i : duplicados) {
        const EventoDTO& e = eventos[i];
        anotar(Severidad::Error,
               QStringLiteral("Hay dos eventos en la posición %1 con orden %2.")
                   .arg(e.despuesDeSlot)
                   .arg(e.orden),
               i);
        eventosConError.insert(i);
    }

    // Solapes o cronología invertida entre eventos con horas explícitas.
    // Es la misma regla que `haySolapeCronologico`: se compara con el fin más
    // tardío visto hasta ahora en el orden (posición, orden).
    int indiceUltimoFin = -1;
    QTime ultimoFin;
    for (int i = 0; i < eventos.size(); ++i) {
        const EventoDTO& e = eventos[i];
        if (!e.inicio.isValid() || !e.fin.isValid() || e.fin <= e.inicio)
            continue;

        if (indiceUltimoFin >= 0 && e.inicio < ultimoFin) {
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» se solapa con «%2». Ajusta sus horas.")
                       .arg(e.nombre, eventos[indiceUltimoFin].nombre),
                   i);
            eventosConError.insert(i);
            eventosConError.insert(indiceUltimoFin);
        }

        if (indiceUltimoFin < 0 || e.fin > ultimoFin) {
            ultimoFin = e.fin;
            indiceUltimoFin = i;
        }
    }

    // Ventana de la posición para eventos con horas explícitas.
    for (int i = 0; i < eventos.size(); ++i) {
        const EventoDTO& e = eventos[i];
        if (!e.inicio.isValid() || !e.fin.isValid())
            continue;
        if (e.despuesDeSlot < 0 || e.despuesDeSlot > turno.numSlots)
            continue;
        if (!eventoDentroDeVentana(e, turno, e.despuesDeSlot, duracionMinutos)) {
            const QPair<QTime, QTime> v =
                ventanaDePosicion(turno, e.despuesDeSlot, duracionMinutos);
            anotar(Severidad::Error,
                   QStringLiteral("El evento «%1» (%2) no cabe en la ventana de la "
                                  "posición %3 (%4).")
                       .arg(e.nombre, detalle::rango(e.inicio, e.fin))
                       .arg(e.despuesDeSlot)
                       .arg(detalle::ventana(v)),
                   i);
            eventosConError.insert(i);
        }
    }

    // Cuánto ocupan los eventos en cada posición y si desplazan la franja
    // siguiente. Es un aviso, no un error: el backend acepta el turno si el
    // total cabe en la ventana.
    QMap<int, int> minutosPorPosicion;
    for (const EventoDTO& e : eventos)
        if (e.despuesDeSlot >= 0 && e.despuesDeSlot <= turno.numSlots
            && e.duracion > 0)
            minutosPorPosicion[e.despuesDeSlot] += e.duracion;

    const bool hayDeficit = deficitDeEncaje(turno, duracionMinutos) > 0;
    QSet<int> posicionesDesplazadas;
    for (auto it = minutosPorPosicion.constBegin();
         it != minutosPorPosicion.constEnd(); ++it) {
        // La ventana de la posición absorbe sus eventos; si suman más que una
        // franja nominal, la siguiente franja empieza más tarde. Es un aviso,
        // no un error: el backend lo acepta si el total cabe en el turno.
        if (it.key() < turno.numSlots && !hayDeficit
            && it.value() > duracionMinutos) {
            posicionesDesplazadas.insert(it.key());
            anotar(Severidad::Aviso,
                   QStringLiteral("Los eventos de la posición %1 suman %2 min y el "
                                  "hueco nominal es de %3 min; la franja siguiente "
                                  "se desplaza.")
                       .arg(it.key())
                       .arg(it.value())
                       .arg(duracionMinutos));
        }
    }

    // Secuencia real: eventos de entrada (posición 0), franja, eventos de su
    // posición, franja…
    QMap<int, QVector<int>> eventosPorPosicion;
    for (int i = 0; i < eventos.size(); ++i) {
        const EventoDTO& e = eventos[i];
        if (e.despuesDeSlot >= 0 && e.despuesDeSlot <= turno.numSlots
            && e.duracion > 0)
            eventosPorPosicion[e.despuesDeSlot].append(i);
    }

    QTime cursor = turno.inicio;
    const auto agregarEventosDe = [&](int posicion) {
        for (int i : eventosPorPosicion.value(posicion)) {
            const EventoDTO& e = eventos[i];

            Bloque bloque;
            bloque.tipo = TipoBloque::Evento;
            bloque.etiqueta = e.nombre;
            bloque.inicio = cursor;
            bloque.fin = cursor.addSecs(e.duracion * 60);
            bloque.indiceEvento = i;

            QString detalle = QStringLiteral("%1 · %2 min")
                                  .arg(detalle::rango(bloque.inicio, bloque.fin))
                                  .arg(e.duracion);
            if (e.inicio.isValid() && e.fin.isValid()) {
                const QString indicado = detalle::rango(e.inicio, e.fin);
                if (indicado != detalle::rango(bloque.inicio, bloque.fin))
                    detalle += QStringLiteral(" · indicado %1").arg(indicado);
            } else if (e.inicio.isValid() != e.fin.isValid()) {
                detalle += QStringLiteral(" · horas incompletas");
            }
            bloque.detalle = detalle;

            if (eventosConError.contains(i))
                bloque.severidad = Severidad::Error;
            else if (posicionesDesplazadas.contains(posicion))
                bloque.severidad = Severidad::Aviso;

            estado.bloques.append(bloque);
            cursor = bloque.fin;
        }
    };

    // La posición 0 precede a la primera franja (acto cívico, izada…).
    agregarEventosDe(0);

    for (int slot = 1; slot <= turno.numSlots; ++slot) {
        Bloque franja;
        franja.tipo = TipoBloque::Franja;
        franja.etiqueta = QStringLiteral("Franja %1").arg(slot);
        franja.inicio = cursor;
        franja.fin = cursor.addSecs(duracionMinutos * 60);
        franja.detalle = QStringLiteral("%1 · %2 min")
                             .arg(detalle::rango(franja.inicio, franja.fin))
                             .arg(duracionMinutos);
        estado.bloques.append(franja);
        cursor = franja.fin;

        agregarEventosDe(slot);
    }

    const int ventanaMin = turno.inicio.secsTo(turno.fin) / 60;
    const int transcurrido = turno.inicio.secsTo(cursor) / 60;
    estado.margenMinutos = ventanaMin - transcurrido;
    estado.deficitMinutos = qMax(0, -estado.margenMinutos);

    // Mensaje canónico de déficit: el mismo que devolverá el backend.
    if (const QString errorEncaje = errorDeEncaje(turno, duracionMinutos);
        !errorEncaje.isEmpty()) {
        anotar(Severidad::Error, errorEncaje);
    }

    if (estado.margenMinutos > 0) {
        Bloque margen;
        margen.tipo = TipoBloque::Margen;
        margen.etiqueta = QStringLiteral("Margen");
        margen.inicio = cursor;
        margen.fin = turno.fin;
        margen.detalle = QStringLiteral("%1 · %2 min sin usar")
                             .arg(detalle::rango(margen.inicio, margen.fin))
                             .arg(estado.margenMinutos);

        if (estado.margenMinutos >= duracionMinutos) {
            margen.severidad = Severidad::Aviso;
            anotar(Severidad::Aviso,
                   QStringLiteral("Sobran %1 min al final; cabe otra franja de %2 "
                                  "min.")
                       .arg(estado.margenMinutos)
                       .arg(duracionMinutos));
        }
        estado.bloques.append(margen);
    } else if (estado.margenMinutos < 0) {
        Bloque margen;
        margen.tipo = TipoBloque::Margen;
        margen.etiqueta = QStringLiteral("Excede el turno");
        margen.detalle = QStringLiteral("%1 min de más").arg(-estado.margenMinutos);
        margen.severidad = Severidad::Error;
        estado.bloques.append(margen);
    }

    return estado;
}

} // namespace TurnoVisual
