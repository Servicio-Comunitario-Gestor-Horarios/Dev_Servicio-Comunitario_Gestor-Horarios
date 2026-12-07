#pragma once

/**
 * @file schedule_editing.hpp
 * @brief Edición manual de clases sobre el documento de visualización.
 *
 * Las **secciones son la fuente canónica**: una clase vive una sola vez en el
 * horario de su sección. Después de cada edición los horarios de los docentes
 * se reconstruyen a partir de las secciones, evitando copias desincronizadas y
 * conflictos de una clase consigo misma.
 *
 * El modelo es puro (JSON + catálogos) y no conoce widgets. La base aporta los
 * catálogos de docentes/materias/aulas para validar disponibilidad y tipo de
 * aula; si no hay base, esas comprobaciones se omiten.
 */

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QString>
#include <QTime>
#include <QVector>

#include "backend/data/franja_horaria.hpp"
#include "common/aforo_aula.hpp"
#include "common/tipo_general.hpp"
#include "schedule_model.hpp"

namespace ScheduleEditing {

struct DocenteCatalogo {
    QString nombre;
    QVector<FranjaHoraria> disponibilidad;
};

struct MateriaCatalogo {
    QString nombre;
    int idTipoAula = -1;
    QString tipoAula;
};

struct AulaCatalogo {
    QString nombre;
    int idTipoAula = -1;
    QString tipoAula;
};

struct Catalogos {
    QVector<DocenteCatalogo> docentes;
    QVector<MateriaCatalogo> materias;
    QVector<AulaCatalogo> aulas;
};

enum class TipoEdicion { Agregar, Editar, Eliminar };

enum class TipoConflicto {
    DatosIncompletos,
    FranjaInvalida,
    SeccionOcupada,
    DocenteOcupado,
    AulaOcupada,
    Disponibilidad,
    TipoAula
};

struct Conflicto {
    TipoConflicto tipo = TipoConflicto::DatosIncompletos;
    bool bloqueante = false;
    QString mensaje;
    QString seccion;
    int dia = 0;
    int franja = 0;
    ScheduleModel::Block bloque;
};

struct Plan {
    TipoEdicion tipo = TipoEdicion::Editar;
    QString seccion;
    ScheduleModel::Block antes;
    ScheduleModel::Block despues;
    int dia = 0;
    int franja = 0;
    int largo = 1;
    QVector<Conflicto> conflictos;
};

inline bool tieneBloqueantes(const QVector<Conflicto>& conflictos)
{
    for (const Conflicto& c : conflictos)
        if (c.bloqueante)
            return true;
    return false;
}

inline QString nombreDia(int dia)
{
    return ScheduleModel::dayNames().value(dia - 1, QString::number(dia));
}

inline QString etiquetaDeFranja(const QJsonObject& root, const ScheduleModel::Ref& ref,
                                int slot)
{
    for (const ScheduleModel::RowDef& row : ScheduleModel::rowsFor(root, ref))
        if (!row.recess && row.slot == slot)
            return row.label;
    return QStringLiteral("Franja %1").arg(slot);
}

inline ScheduleModel::Ref refSeccion(const QJsonObject& root, const QString& nombre)
{
    for (const ScheduleModel::Ref& r : ScheduleModel::allRefs(root))
        if (r.kind == ScheduleModel::OwnerKind::Section && r.name == nombre)
            return r;
    return {};
}

inline QString seccionDe(const ScheduleModel::Ref& origen,
                         const ScheduleModel::Block& bloque)
{
    if (origen.kind == ScheduleModel::OwnerKind::Section)
        return origen.name;
    return bloque.curso;
}

/// Dos bloques son la misma clase si coinciden materia, docente y aula. El
/// `curso` se ignora: la copia de la sección no lo lleva y la del docente sí.
inline bool esMismaClase(const ScheduleModel::Block& a,
                         const ScheduleModel::Block& b)
{
    return a.materia == b.materia && a.profesor == b.profesor && a.aula == b.aula;
}

inline const DocenteCatalogo* docenteDe(const Catalogos& c, const QString& nombre)
{
    for (const DocenteCatalogo& d : c.docentes)
        if (d.nombre == nombre)
            return &d;
    return nullptr;
}

inline const MateriaCatalogo* materiaDe(const Catalogos& c, const QString& nombre)
{
    for (const MateriaCatalogo& m : c.materias)
        if (m.nombre == nombre)
            return &m;
    return nullptr;
}

inline const AulaCatalogo* aulaDe(const Catalogos& c, const QString& nombre)
{
    for (const AulaCatalogo& a : c.aulas)
        if (a.nombre == nombre)
            return &a;
    return nullptr;
}

/// Aforo simultáneo del aula: cancha 2, resto 1 (misma regla que el solver).
inline int aforoDeAula(const Catalogos& c, const QString& nombre)
{
    const AulaCatalogo* a = aulaDe(c, nombre);
    if (!a)
        return 1;
    return aforo_aula::aforoDeClave(tipo_general::claveNormalizada(a->tipoAula));
}

inline bool franjaCubre(const FranjaHoraria& f, int dia, const QTime& inicio,
                        const QTime& fin)
{
    return f.dia == dia && f.inicio <= inicio && f.fin >= fin;
}

inline QTime horaDe(const QString& texto)
{
    return QTime::fromString(texto, QStringLiteral("HH:mm"));
}

inline void agregarUnico(QVector<Conflicto>& out, const Conflicto& c)
{
    for (const Conflicto& existente : out)
        if (existente.tipo == c.tipo && existente.seccion == c.seccion
            && existente.dia == c.dia && existente.franja == c.franja
            && existente.mensaje == c.mensaje)
            return;
    out.append(c);
}

/// Valida el plan contra el documento y los catálogos.
inline QVector<Conflicto> validar(const QJsonObject& root, const Plan& plan,
                                  const Catalogos& catalogos)
{
    QVector<Conflicto> out;

    const ScheduleModel::Ref ref = refSeccion(root, plan.seccion);
    if (ref.sectionIndex < 0) {
        Conflicto c;
        c.tipo = TipoConflicto::DatosIncompletos;
        c.bloqueante = true;
        c.mensaje = QStringLiteral("La sección «%1» no está en el horario.")
                        .arg(plan.seccion);
        out.append(c);
        return out;
    }

    if (plan.tipo != TipoEdicion::Eliminar) {
        QStringList faltantes;
        if (plan.despues.materia.trimmed().isEmpty()) faltantes << QStringLiteral("materia");
        if (plan.despues.profesor.trimmed().isEmpty()) faltantes << QStringLiteral("docente");
        if (plan.despues.aula.trimmed().isEmpty()) faltantes << QStringLiteral("aula");
        if (!faltantes.isEmpty()) {
            Conflicto c;
            c.tipo = TipoConflicto::DatosIncompletos;
            c.bloqueante = true;
            c.mensaje = QStringLiteral("Falta completar: %1.").arg(faltantes.join(", "));
            out.append(c);
            return out;
        }
    }

    if (plan.dia < 1 || plan.largo < 1) {
        Conflicto c;
        c.tipo = TipoConflicto::FranjaInvalida;
        c.bloqueante = true;
        c.mensaje = QStringLiteral("El día o la duración de la clase no son válidos.");
        out.append(c);
        return out;
    }

    const QVector<ScheduleModel::RowDef> rows =
        ScheduleModel::rowsFor(root, ref);
    if (!ScheduleModel::franjasSeguidas(rows, plan.franja, plan.largo)) {
        Conflicto c;
        c.tipo = TipoConflicto::FranjaInvalida;
        c.bloqueante = true;
        c.mensaje = QStringLiteral("La clase de %1 franja(s) no cabe desde esa franja: "
                                   "el turno termina o hay un receso en medio.")
                        .arg(plan.largo);
        out.append(c);
        return out;
    }

    if (plan.tipo == TipoEdicion::Eliminar)
        return out;

    const QJsonObject schedSeccion = ScheduleModel::scheduleOf(root, ref);

    // La sección no puede tener otra clase en las franjas objetivo.
    for (int i = 0; i < plan.largo; ++i) {
        const int slot = plan.franja + i;
        const ScheduleModel::Block actual =
            ScheduleModel::getBlock(schedSeccion, plan.dia, slot);
        if (actual.isEmpty()) continue;
        if (plan.tipo == TipoEdicion::Editar
            && esMismaClase(actual, plan.antes))
            continue;

        Conflicto c;
        c.tipo = TipoConflicto::SeccionOcupada;
        c.bloqueante = true;
        c.seccion = plan.seccion;
        c.dia = plan.dia;
        c.franja = slot;
        c.bloque = actual;
        c.mensaje = QStringLiteral("La sección «%1» ya tiene «%2» el %3, %4.")
                        .arg(plan.seccion, actual.materia, nombreDia(plan.dia),
                             etiquetaDeFranja(root, ref, slot));
        agregarUnico(out, c);
    }

    // Docente y aula: se comparan contra las demás secciones. Las secciones
    // son la fuente canónica y cada clase aparece una sola vez.
    QSet<QString> vistos;
    QMap<int, QStringList> seccionesPorSlot;
    const int aforoAula = aforoDeAula(catalogos, plan.despues.aula);
    if (!plan.despues.aula.isEmpty()) {
        for (const ScheduleModel::Ref& otra : ScheduleModel::allRefs(root)) {
            if (otra.kind != ScheduleModel::OwnerKind::Section) continue;
            if (otra.name == plan.seccion) continue;
            const QJsonObject schedOtra = ScheduleModel::scheduleOf(root, otra);
            for (int i = 0; i < plan.largo; ++i) {
                const int slot = plan.franja + i;
                const ScheduleModel::Block b =
                    ScheduleModel::getBlock(schedOtra, plan.dia, slot);
                if (!b.isEmpty() && b.aula == plan.despues.aula)
                    seccionesPorSlot[slot] << otra.name;
            }
        }
    }

    for (const ScheduleModel::Ref& otra : ScheduleModel::allRefs(root)) {
        if (otra.kind != ScheduleModel::OwnerKind::Section) continue;
        if (otra.name == plan.seccion) continue;

        const QJsonObject schedOtra = ScheduleModel::scheduleOf(root, otra);
        for (int i = 0; i < plan.largo; ++i) {
            const int slot = plan.franja + i;
            const ScheduleModel::Block b =
                ScheduleModel::getBlock(schedOtra, plan.dia, slot);
            if (b.isEmpty()) continue;

            const QString franja = etiquetaDeFranja(root, otra, slot);
            if (!plan.despues.profesor.isEmpty()
                && b.profesor == plan.despues.profesor) {
                const QString clave = QStringLiteral("P|%1|%2|%3|%4")
                                          .arg(otra.name)
                                          .arg(plan.dia)
                                          .arg(slot)
                                          .arg(b.materia);
                if (!vistos.contains(clave)) {
                    vistos.insert(clave);
                    Conflicto c;
                    c.tipo = TipoConflicto::DocenteOcupado;
                    c.seccion = otra.name;
                    c.dia = plan.dia;
                    c.franja = slot;
                    c.bloque = b;
                    c.mensaje = QStringLiteral(
                                    "El docente «%1» ya tiene «%2» en «%3» el %4, %5.")
                                    .arg(plan.despues.profesor, b.materia, otra.name,
                                         nombreDia(plan.dia), franja);
                    agregarUnico(out, c);
                }
            }
        }
    }

    // Aula: la clase nueva ocupa una plaza más. Solo es conflicto si se supera el aforo
    // del tipo (cancha 2, resto 1).
    for (auto it = seccionesPorSlot.constBegin(); it != seccionesPorSlot.constEnd(); ++it) {
        QStringList secciones = it.value();
        if (!secciones.contains(plan.seccion))
            secciones << plan.seccion;
        if (secciones.size() <= aforoAula)
            continue;

        const int slot = it.key();
        Conflicto c;
        c.tipo = TipoConflicto::AulaOcupada;
        c.seccion = plan.seccion;
        c.dia = plan.dia;
        c.franja = slot;
        c.bloque = plan.despues;
        c.mensaje = QStringLiteral("El aula «%1» tiene %2 clases simultáneas (%3) el %4, "
                                   "%5; su aforo es %6.")
                        .arg(plan.despues.aula)
                        .arg(secciones.size())
                        .arg(secciones.join(QStringLiteral(", ")))
                        .arg(nombreDia(plan.dia))
                        .arg(etiquetaDeFranja(root, ref, slot))
                        .arg(aforoAula);
        agregarUnico(out, c);
    }

    // Disponibilidad del docente.
    if (const DocenteCatalogo* d = docenteDe(catalogos, plan.despues.profesor)) {
        for (int i = 0; i < plan.largo; ++i) {
            const int slot = plan.franja + i;
            const ScheduleModel::RowDef* fila = nullptr;
            for (const ScheduleModel::RowDef& row : rows)
                if (!row.recess && row.slot == slot) {
                    fila = &row;
                    break;
                }
            if (!fila) continue;
            const QTime inicio = horaDe(fila->horaInicio);
            const QTime fin = horaDe(fila->horaFin);
            if (!inicio.isValid() || !fin.isValid()) continue;

            bool disponible = false;
            for (const FranjaHoraria& f : d->disponibilidad)
                if (franjaCubre(f, plan.dia, inicio, fin)) {
                    disponible = true;
                    break;
                }
            if (!disponible) {
                Conflicto c;
                c.tipo = TipoConflicto::Disponibilidad;
                c.seccion = plan.seccion;
                c.dia = plan.dia;
                c.franja = slot;
                c.mensaje = QStringLiteral(
                                "El docente «%1» no está disponible el %2, %3.")
                                .arg(plan.despues.profesor, nombreDia(plan.dia),
                                     fila->label);
                agregarUnico(out, c);
            }
        }
    }

    // Tipo de aula.
    if (const MateriaCatalogo* m = materiaDe(catalogos, plan.despues.materia)) {
        if (const AulaCatalogo* a = aulaDe(catalogos, plan.despues.aula)) {
            if (m->idTipoAula >= 0 && a->idTipoAula >= 0
                && m->idTipoAula != a->idTipoAula) {
                Conflicto c;
                c.tipo = TipoConflicto::TipoAula;
                c.seccion = plan.seccion;
                c.dia = plan.dia;
                c.franja = plan.franja;
                c.mensaje = QStringLiteral(
                                "El aula «%1» es de tipo «%2» y la materia «%3» "
                                "requiere «%4».")
                                .arg(plan.despues.aula, a->tipoAula,
                                     plan.despues.materia, m->tipoAula);
                agregarUnico(out, c);
            }
        }
    }

    return out;
}

inline void reconstruirDocentes(QJsonObject& root);

/// Aplica el plan y reconstruye los horarios de los docentes desde secciones.
inline void aplicar(QJsonObject& root, const Plan& plan)
{
    const ScheduleModel::Ref ref = refSeccion(root, plan.seccion);
    if (ref.sectionIndex < 0)
        return;

    QJsonObject sched = ScheduleModel::scheduleOf(root, ref);

    if (plan.tipo == TipoEdicion::Editar || plan.tipo == TipoEdicion::Eliminar) {
        for (int i = 0; i < plan.largo; ++i) {
            const int slot = plan.franja + i;
            const ScheduleModel::Block actual =
                ScheduleModel::getBlock(sched, plan.dia, slot);
            if (plan.antes.isEmpty() || esMismaClase(actual, plan.antes))
                ScheduleModel::setBlock(sched, plan.dia, slot, {});
        }
    }

    if (plan.tipo == TipoEdicion::Agregar || plan.tipo == TipoEdicion::Editar) {
        ScheduleModel::Block nuevo = plan.despues;
        nuevo.curso.clear();
        for (int i = 0; i < plan.largo; ++i)
            ScheduleModel::setBlock(sched, plan.dia, plan.franja + i, nuevo);
    }

    ScheduleModel::setSchedule(root, ref, sched);
    reconstruirDocentes(root);
}

/// Reconstruye `teachers[*].schedule` a partir de las secciones.
inline void reconstruirDocentes(QJsonObject& root)
{
    QJsonArray teachers = root.value(QStringLiteral("teachers")).toArray();
    QHash<QString, int> indice;
    QVector<QJsonObject> horarios;
    horarios.reserve(teachers.size());

    for (int i = 0; i < teachers.size(); ++i) {
        const QString nombre =
            teachers.at(i).toObject().value(QStringLiteral("name")).toString();
        indice.insert(nombre, i);
        horarios.append(QJsonObject());
    }

    for (const ScheduleModel::Ref& ref : ScheduleModel::allRefs(root)) {
        if (ref.kind != ScheduleModel::OwnerKind::Section) continue;
        const QJsonObject sched = ScheduleModel::scheduleOf(root, ref);
        for (auto itDia = sched.constBegin(); itDia != sched.constEnd(); ++itDia) {
            const int dia = itDia.key().toInt();
            const QJsonObject diaObj = itDia.value().toObject();
            for (auto itSlot = diaObj.constBegin(); itSlot != diaObj.constEnd();
                 ++itSlot) {
                const int slot = itSlot.key().toInt();
                ScheduleModel::Block b =
                    ScheduleModel::parseBlock(itSlot.value());
                if (b.isEmpty() || b.profesor.trimmed().isEmpty())
                    continue;

                int idx = indice.value(b.profesor, -1);
                if (idx < 0) {
                    QJsonObject t;
                    t.insert(QStringLiteral("name"), b.profesor);
                    teachers.append(t);
                    horarios.append(QJsonObject());
                    idx = teachers.size() - 1;
                    indice.insert(b.profesor, idx);
                }

                b.curso = ref.name;
                ScheduleModel::setBlock(horarios[idx], dia, slot, b);
            }
        }
    }

    for (int i = 0; i < teachers.size(); ++i) {
        QJsonObject t = teachers.at(i).toObject();
        t.insert(QStringLiteral("schedule"), horarios.value(i));
        teachers[i] = t;
    }
    root.insert(QStringLiteral("teachers"), teachers);
}

/// Conflictos de todo el documento (para marcar la rejilla).
inline QVector<Conflicto> conflictosGlobales(const QJsonObject& root,
                                             const Catalogos& catalogos)
{
    struct Entrada {
        QString seccion;
        int dia = 0;
        int slot = 0;
        ScheduleModel::Block bloque;
    };
    QVector<Entrada> entradas;

    for (const ScheduleModel::Ref& ref : ScheduleModel::allRefs(root)) {
        if (ref.kind != ScheduleModel::OwnerKind::Section) continue;
        const QJsonObject sched = ScheduleModel::scheduleOf(root, ref);
        for (auto itDia = sched.constBegin(); itDia != sched.constEnd(); ++itDia) {
            const int dia = itDia.key().toInt();
            const QJsonObject diaObj = itDia.value().toObject();
            for (auto itSlot = diaObj.constBegin(); itSlot != diaObj.constEnd();
                 ++itSlot) {
                const ScheduleModel::Block b =
                    ScheduleModel::parseBlock(itSlot.value());
                if (b.isEmpty()) continue;
                entradas.append(Entrada{ref.name, dia, itSlot.key().toInt(), b});
            }
        }
    }

    QVector<Conflicto> out;
    QMap<QString, QVector<Entrada>> porAula;

    for (int i = 0; i < entradas.size(); ++i) {
        const Entrada& a = entradas.at(i);
        for (int j = i + 1; j < entradas.size(); ++j) {
            const Entrada& b = entradas.at(j);
            if (a.dia != b.dia || a.slot != b.slot) continue;

            const bool mismoDocente = !a.bloque.profesor.isEmpty()
                                   && a.bloque.profesor == b.bloque.profesor;
            if (mismoDocente) {
                Conflicto ca;
                ca.tipo = TipoConflicto::DocenteOcupado;
                ca.seccion = a.seccion;
                ca.dia = a.dia;
                ca.franja = a.slot;
                ca.bloque = a.bloque;
                ca.mensaje = QStringLiteral("El docente «%1» está en «%2» y «%3» el %4.")
                                 .arg(a.bloque.profesor, a.seccion, b.seccion,
                                      nombreDia(a.dia));
                agregarUnico(out, ca);

                Conflicto cb = ca;
                cb.seccion = b.seccion;
                cb.bloque = b.bloque;
                cb.mensaje = QStringLiteral("El docente «%1» está en «%2» y «%3» el %4.")
                                 .arg(b.bloque.profesor, b.seccion, a.seccion,
                                      nombreDia(b.dia));
                agregarUnico(out, cb);
            }
        }

        if (!a.bloque.aula.isEmpty()) {
            porAula[QStringLiteral("%1|%2|%3")
                        .arg(a.dia)
                        .arg(a.slot)
                        .arg(a.bloque.aula)]
                .append(a);
        }
    }

    // Conflicto de aula: solo cuando se supera el aforo del tipo. La cancha admite
    // dos clases simultáneas; el resto, una. Se emite un conflicto por clase para
    // que la rejilla marque todas las celdas implicadas, pero el mensaje es el mismo.
    for (auto it = porAula.constBegin(); it != porAula.constEnd(); ++it) {
        const QVector<Entrada>& grupo = it.value();
        if (grupo.size() < 2)
            continue;

        const int aforo = aforoDeAula(catalogos, grupo.first().bloque.aula);
        if (grupo.size() <= aforo)
            continue;

        QStringList secciones;
        for (const Entrada& e : grupo)
            if (!secciones.contains(e.seccion))
                secciones << e.seccion;

        const QString mensaje =
            QStringLiteral("El aula «%1» tiene %2 clases simultáneas (%3) el %4, %5; "
                           "su aforo es %6.")
                .arg(grupo.first().bloque.aula)
                .arg(grupo.size())
                .arg(secciones.join(QStringLiteral(", ")))
                .arg(nombreDia(grupo.first().dia))
                .arg(etiquetaDeFranja(root,
                                      refSeccion(root, grupo.first().seccion),
                                      grupo.first().slot))
                .arg(aforo);

        for (const Entrada& e : grupo) {
            Conflicto c;
            c.tipo = TipoConflicto::AulaOcupada;
            c.seccion = e.seccion;
            c.dia = e.dia;
            c.franja = e.slot;
            c.bloque = e.bloque;
            c.mensaje = mensaje;
            agregarUnico(out, c);
        }
    }

    // Disponibilidad y tipo de aula de cada clase existente.
    for (const Entrada& e : entradas) {
        const ScheduleModel::Ref ref = refSeccion(root, e.seccion);
        const QVector<ScheduleModel::RowDef> rows =
            ScheduleModel::rowsFor(root, ref);
        const ScheduleModel::RowDef* fila = nullptr;
        for (const ScheduleModel::RowDef& row : rows)
            if (!row.recess && row.slot == e.slot) {
                fila = &row;
                break;
            }

        if (const DocenteCatalogo* d = docenteDe(catalogos, e.bloque.profesor)) {
            if (fila) {
                const QTime inicio = horaDe(fila->horaInicio);
                const QTime fin = horaDe(fila->horaFin);
                if (inicio.isValid() && fin.isValid()) {
                    bool disponible = false;
                    for (const FranjaHoraria& f : d->disponibilidad)
                        if (franjaCubre(f, e.dia, inicio, fin)) {
                            disponible = true;
                            break;
                        }
                    if (!disponible) {
                        Conflicto c;
                        c.tipo = TipoConflicto::Disponibilidad;
                        c.seccion = e.seccion;
                        c.dia = e.dia;
                        c.franja = e.slot;
                        c.bloque = e.bloque;
                        c.mensaje = QStringLiteral(
                                        "El docente «%1» no está disponible el %2, %3.")
                                        .arg(e.bloque.profesor, nombreDia(e.dia),
                                             fila->label);
                        agregarUnico(out, c);
                    }
                }
            }
        }

        if (const MateriaCatalogo* m = materiaDe(catalogos, e.bloque.materia)) {
            if (const AulaCatalogo* a = aulaDe(catalogos, e.bloque.aula)) {
                if (m->idTipoAula >= 0 && a->idTipoAula >= 0
                    && m->idTipoAula != a->idTipoAula) {
                    Conflicto c;
                    c.tipo = TipoConflicto::TipoAula;
                    c.seccion = e.seccion;
                    c.dia = e.dia;
                    c.franja = e.slot;
                    c.bloque = e.bloque;
                    c.mensaje = QStringLiteral(
                                    "El aula «%1» es de tipo «%2» y la materia «%3» "
                                    "requiere «%4».")
                                    .arg(e.bloque.aula, a->tipoAula,
                                         e.bloque.materia, m->tipoAula);
                    agregarUnico(out, c);
                }
            }
        }
    }

    return out;
}

} // namespace ScheduleEditing
