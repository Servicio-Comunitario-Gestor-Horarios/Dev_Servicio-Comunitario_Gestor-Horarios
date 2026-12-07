#include "backend/solver/config/solver_config.hpp"

#include "backend/services/calculo_eventos.hpp"
#include "backend/services/duracion_horaria.hpp"
#include "backend/solver/config/contrato_solver.hpp"

#include <QJsonArray>
#include <QJsonValue>
#include <QMap>
#include <QPair>
#include <QStringList>
#include <QTime>

#include <cmath>

namespace {

const QString FORMATO_HORA = QStringLiteral("HH:mm");

QString formatearHora(const QTime& hora)
{
    return hora.isValid() ? hora.toString(FORMATO_HORA) : QStringLiteral("—");
}

QString formatearIntervalo(const QTime& inicio, const QTime& fin)
{
    return QStringLiteral("%1–%2").arg(formatearHora(inicio), formatearHora(fin));
}

/// Nombre legible del curso para los mensajes al usuario: «2.º A».
QString cursoLegible(int anio, const QString& seccion)
{
    return QStringLiteral("%1.º %2").arg(anio).arg(seccion);
}

/// Une nombres con comas y «y»: «Ana», «Ana y Luis», «Ana, Luis y Eva».
QString listaNombres(const QStringList& nombres)
{
    if (nombres.isEmpty())
        return {};
    if (nombres.size() == 1)
        return nombres.first();
    QStringList todos = nombres;
    const QString ultimo = todos.takeLast();
    return QStringLiteral("%1 y %2").arg(todos.join(QStringLiteral(", ")), ultimo);
}

/// Mensaje de validación con una acción concreta para el usuario.
QString mensajeConAccion(const QString& problema, const QString& accion)
{
    return QStringLiteral("%1\n\n%2").arg(problema, accion);
}

/// Mensajes de contrato/configuración que el usuario no puede corregir desde la pantalla.
/// El detalle técnico queda en el log, no en el diálogo.
QString errorInterno(const QString& detalleTecnico)
{
    qWarning() << "Validación interna del solver:" << detalleTecnico;
    return QStringLiteral(
        "Error interno de configuración del horario. Vuelve a cargar el preset o "
        "guarda la configuración de nuevo. Si persiste, contacta con soporte.");
}

QString nombreMateria(const SolverConfig& c, int materiaIDx)
{
    if (materiaIDx >= 0 && materiaIDx < c.materias.size())
        return c.materias[materiaIDx].nombre;
    return QStringLiteral("la materia seleccionada");
}

bool turnosSeSolapan(const SolverConfig& c, const QString& turnoA, const QString& turnoB)
{
    const QVector<int> a = slotsTurno(c, turnoA);
    const QVector<int> b = slotsTurno(c, turnoB);
    for (int slot : a)
        if (b.contains(slot))
            return true;
    return false;
}

int leerEntero(const QJsonObject& obj, const char* clave, int porDefecto = 0)
{
    return obj.contains(QLatin1String(clave))
               ? obj.value(QLatin1String(clave)).toInt(porDefecto)
               : porDefecto;
}

QString leerTexto(const QJsonObject& obj, const char* clave)
{
    return obj.value(QLatin1String(clave)).toString();
}

QVector<int> leerEnteros(const QJsonArray& arr)
{
    QVector<int> valores;
    valores.reserve(arr.size());
    for (const QJsonValue& valor : arr)
        valores.append(valor.toInt());
    return valores;
}

QJsonArray aJson(const QVector<int>& valores)
{
    QJsonArray arr;
    for (int valor : valores) arr.append(valor);
    return arr;
}

/* ── Dimensiones ── */
DimensionesConfig parsearDimensiones(const QJsonObject& obj)
{
    DimensionesConfig d;
    d.num_profesores = leerEntero(obj, "num_profesores");
    d.num_materias   = leerEntero(obj, "num_materias");
    d.num_aulas      = leerEntero(obj, "num_aulas");
    d.num_cursos     = leerEntero(obj, "num_cursos");
    d.num_dias       = leerEntero(obj, "num_dias");
    d.num_slots_dia  = leerEntero(obj, "num_slots_dia");
    return d;
}
QJsonObject aJson(const DimensionesConfig& d)
{
    QJsonObject obj;
    obj["num_profesores"] = d.num_profesores;
    obj["num_materias"]   = d.num_materias;
    obj["num_aulas"]      = d.num_aulas;
    obj["num_cursos"]     = d.num_cursos;
    obj["num_dias"]       = d.num_dias;
    obj["num_slots_dia"]  = d.num_slots_dia;
    return obj;
}

/* ── Franja horaria ── */
FranjaHorariaConfig parsearFranjaHoraria(const QJsonObject& obj)
{
    FranjaHorariaConfig f;
    f.duracion_minutos = leerEntero(obj, "duracion_minutos");
    f.slots_por_turno  = leerEntero(obj, "slots_por_turno");
    return f;
}
QJsonObject aJson(const FranjaHorariaConfig& f)
{
    QJsonObject obj;
    obj["duracion_minutos"] = f.duracion_minutos;
    obj["slots_por_turno"]  = f.slots_por_turno;
    return obj;
}

/* ── Turnos ── */
TurnosConfig parsearTurnos(const QJsonObject& obj)
{
    TurnosConfig tc;
    for (const QJsonValue& valor : obj["turnos"].toArray()) {
        const QJsonObject o = valor.toObject();
        TurnoConfig t;
        t.nombre = leerTexto(o, "nombre");
        t.slot   = leerEnteros(o["slot"].toArray());
        t.inicio = leerTexto(o, "inicio");
        t.fin    = leerTexto(o, "fin");
        tc.turnos.append(t);
    }
    return tc;
}
QJsonObject aJson(const TurnosConfig& tc)
{
    QJsonArray arr;
    for (const TurnoConfig& t : tc.turnos) {
        QJsonObject obj;
        obj["nombre"] = t.nombre;
        obj["slot"]   = aJson(t.slot);
        obj["inicio"] = t.inicio;
        obj["fin"]    = t.fin;
        arr.append(obj);
    }
    QJsonObject obj;
    obj["turnos"] = arr;
    return obj;
}

/* ── Eventos del turno ── */
QVector<EventoConfig> parsearEventos(const QJsonArray& arr)
{
    QVector<EventoConfig> eventos;
    eventos.reserve(arr.size());
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        EventoConfig e;
        e.nombre           = leerTexto(o, "nombre");
        e.turno            = leerTexto(o, "turno");
        e.despues_de_slot  = leerEntero(o, "despues_de_slot");
        e.orden            = leerEntero(o, "orden");
        e.duracion         = leerEntero(o, "duracion");
        e.inicio           = leerTexto(o, "inicio");
        e.fin              = leerTexto(o, "fin");
        eventos.append(e);
    }
    return eventos;
}
QJsonArray aJson(const QVector<EventoConfig>& eventos)
{
    QJsonArray arr;
    for (const EventoConfig& e : eventos) {
        QJsonObject obj;
        obj["nombre"]          = e.nombre;
        obj["turno"]           = e.turno;
        obj["despues_de_slot"] = e.despues_de_slot;
        obj["orden"]           = e.orden;
        obj["duracion"]        = e.duracion;
        obj["inicio"]          = e.inicio;
        obj["fin"]             = e.fin;
        arr.append(obj);
    }
    return arr;
}

/* ── Planes embebidos ── */
QVector<PlanSolverConfig> parsearPlanes(const QJsonArray& arr)
{
    QVector<PlanSolverConfig> planes;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        PlanSolverConfig plan;
        plan.codigo = leerTexto(o, "codigo");
        for (const QJsonValue& mv : o["materias"].toArray()) {
            const QJsonObject mo = mv.toObject();
            PlanMateriaConfig m;
            m.materiaIDx     = leerEntero(mo, "materia_idx");
            m.curso          = leerEntero(mo, "curso");
            m.horasSemanales = leerEntero(mo, "horas_semanales");
            plan.materias.append(m);
        }
        planes.append(plan);
    }
    return planes;
}
QJsonArray aJson(const QVector<PlanSolverConfig>& planes)
{
    QJsonArray arr;
    for (const PlanSolverConfig& plan : planes) {
        QJsonArray mats;
        for (const PlanMateriaConfig& m : plan.materias) {
            QJsonObject mo;
            mo["materia_idx"]     = m.materiaIDx;
            mo["curso"]           = m.curso;
            mo["horas_semanales"] = m.horasSemanales;
            mats.append(mo);
        }
        QJsonObject obj;
        obj["codigo"]   = plan.codigo;
        obj["materias"] = mats;
        arr.append(obj);
    }
    return arr;
}

/* ── Cursos ── */
QVector<CursoSolverConfig> parsearCursos(const QJsonArray& arr)
{
    QVector<CursoSolverConfig> cursos;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        CursoSolverConfig c;
        c.anio            = leerEntero(o, "anio");
        c.seccion         = leerTexto(o, "seccion");
        c.turno           = leerTexto(o, "turno");
        c.num_estudiantes = leerEntero(o, "num_estudiantes", -1);
        c.plan            = leerTexto(o, "plan");
        c.aula            = leerEntero(o, "aula", -1);
        cursos.append(c);
    }
    return cursos;
}
QJsonArray aJson(const QVector<CursoSolverConfig>& cursos)
{
    QJsonArray arr;
    for (const CursoSolverConfig& c : cursos) {
        QJsonObject obj;
        obj["anio"]            = c.anio;
        obj["seccion"]         = c.seccion;
        obj["turno"]           = c.turno;
        obj["num_estudiantes"] = c.num_estudiantes;
        obj["plan"]            = c.plan;
        obj["aula"]            = c.aula;
        arr.append(obj);
    }
    return arr;
}

/* ── Profesores ── */
QVector<MateriaSuplente> parsearMateriasSuplentes(const QJsonArray& arr)
{
    QVector<MateriaSuplente> suplentes;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        MateriaSuplente m;
        m.materiaIDx = leerEntero(o, "materia_idx");
        m.peso       = leerEntero(o, "peso");
        m.plan       = leerTexto(o, "plan");
        suplentes.append(m);
    }
    return suplentes;
}
QJsonArray aJson(const QVector<MateriaSuplente>& suplentes)
{
    QJsonArray arr;
    for (const MateriaSuplente& m : suplentes) {
        QJsonObject obj;
        obj["materia_idx"] = m.materiaIDx;
        obj["peso"]        = m.peso;
        if (!m.plan.isEmpty())
            obj["plan"] = m.plan;
        arr.append(obj);
    }
    return arr;
}
QVector<AsignacionMateria> parsearAsignacionesPlan(const QJsonArray& arr)
{
    QVector<AsignacionMateria> asignaciones;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        AsignacionMateria a;
        a.materiaIDx = leerEntero(o, "materia_idx");
        a.plan       = leerTexto(o, "plan");
        asignaciones.append(a);
    }
    return asignaciones;
}
QJsonArray aJson(const QVector<AsignacionMateria>& asignaciones)
{
    QJsonArray arr;
    for (const AsignacionMateria& a : asignaciones) {
        QJsonObject obj;
        obj["materia_idx"] = a.materiaIDx;
        if (!a.plan.isEmpty())
            obj["plan"] = a.plan;
        arr.append(obj);
    }
    return arr;
}
QVector<Disponibilidad> parsearDisponibilidad(const QJsonArray& arr)
{
    QVector<Disponibilidad> disp;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        Disponibilidad d;
        d.dia  = leerEntero(o, "dia");
        d.slot = leerEnteros(o["slot"].toArray());
        disp.append(d);
    }
    return disp;
}
QJsonArray aJson(const QVector<Disponibilidad>& disp)
{
    QJsonArray arr;
    for (const Disponibilidad& d : disp) {
        QJsonObject obj;
        obj["dia"]  = d.dia;
        obj["slot"] = aJson(d.slot);
        arr.append(obj);
    }
    return arr;
}
QVector<ProfesorSolverConfig> parsearProfesores(const QJsonArray& arr)
{
    QVector<ProfesorSolverConfig> profesores;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        ProfesorSolverConfig p;
        p.nombre             = leerTexto(o, "nombre");
        p.horas_requeridas   = leerEntero(o, "horas_requeridas", -1);
        p.horas_aula         = leerEntero(o, "horas_aula");
        p.turno              = leerTexto(o, "turno");
        p.plan               = leerTexto(o, "plan");
        p.anios              = leerEnteros(o["anios"].toArray());
        p.materias_asignadas = leerEnteros(o["materias_asignadas"].toArray());
        p.materias_asignadas_plan =
            parsearAsignacionesPlan(o["materias_asignadas_plan"].toArray());
        p.materias_suplente  = parsearMateriasSuplentes(o["materias_suplente"].toArray());
        p.disponibilidad     = parsearDisponibilidad(o["disponibilidad"].toArray());
        profesores.append(p);
    }
    return profesores;
}
QJsonArray aJson(const QVector<ProfesorSolverConfig>& profesores)
{
    QJsonArray arr;
    for (const ProfesorSolverConfig& p : profesores) {
        QJsonObject obj;
        obj["nombre"]             = p.nombre;
        obj["horas_requeridas"]   = p.horas_requeridas;
        obj["horas_aula"]         = p.horas_aula;
        obj["turno"]              = p.turno;
        obj["plan"]               = p.plan;
        obj["anios"]              = aJson(p.anios);
        obj["materias_asignadas"] = aJson(p.materias_asignadas);
        if (!p.materias_asignadas_plan.isEmpty())
            obj["materias_asignadas_plan"] = aJson(p.materias_asignadas_plan);
        obj["materias_suplente"]  = aJson(p.materias_suplente);
        obj["disponibilidad"]     = aJson(p.disponibilidad);
        arr.append(obj);
    }
    return arr;
}

/* ── Preferencias (013): sección OPCIONAL, ya proyectada ── */
QVector<PreferenciaSolverConfig> parsearPreferencias(const QJsonArray& arr)
{
    QVector<PreferenciaSolverConfig> preferencias;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        PreferenciaSolverConfig p;
        p.docente = leerEntero(o, "docente", -1);
        p.dia     = leerEntero(o, "dia", -1);
        p.slot    = leerEnteros(o["slot"].toArray());
        p.sentido = leerTexto(o, "sentido");
        preferencias.append(p);
    }
    return preferencias;
}
QJsonArray aJson(const QVector<PreferenciaSolverConfig>& preferencias)
{
    QJsonArray arr;
    for (const PreferenciaSolverConfig& p : preferencias) {
        QJsonObject obj;
        obj["docente"] = p.docente;
        obj["dia"]     = p.dia;
        obj["slot"]    = aJson(p.slot);
        obj["sentido"] = p.sentido;
        arr.append(obj);
    }
    return arr;
}

/* ── Materias / Aulas ── */
QVector<MateriaSolverConfig> parsearMaterias(const QJsonArray& arr)
{
    QVector<MateriaSolverConfig> materias;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        MateriaSolverConfig m;
        m.nombre = leerTexto(o, "nombre");
        m.tipo   = leerTexto(o, "tipo");
        materias.append(m);
    }
    return materias;
}
QJsonArray aJson(const QVector<MateriaSolverConfig>& materias)
{
    QJsonArray arr;
    for (const MateriaSolverConfig& m : materias) {
        QJsonObject obj;
        obj["nombre"] = m.nombre;
        obj["tipo"]   = m.tipo;
        arr.append(obj);
    }
    return arr;
}
QVector<AulaSolverConfig> parsearAulas(const QJsonArray& arr)
{
    QVector<AulaSolverConfig> aulas;
    for (const QJsonValue& valor : arr) {
        const QJsonObject o = valor.toObject();
        AulaSolverConfig a;
        a.nombre    = leerTexto(o, "nombre");
        a.tipo      = leerTexto(o, "tipo");
        a.capacidad = leerEntero(o, "capacidad");
        aulas.append(a);
    }
    return aulas;
}
QJsonArray aJson(const QVector<AulaSolverConfig>& aulas)
{
    QJsonArray arr;
    for (const AulaSolverConfig& a : aulas) {
        QJsonObject obj;
        obj["nombre"]    = a.nombre;
        obj["tipo"]      = a.tipo;
        obj["capacidad"] = a.capacidad;
        arr.append(obj);
    }
    return arr;
}

/* ── Validaciones V1–V19 (RF-11 de la 005, RF-5 de la 010, RF-7 de la 013). Devuelven "" si OK. ── */

/// V4/V6/V12: indice dentro de [0, tamano).
QString validarIndice(int indice, int tamano, const QString& campo)
{
    if (indice < 0 || indice >= tamano)
        return errorInterno(QStringLiteral("%1: índice %2 fuera de rango [0,%3).")
                                .arg(campo).arg(indice).arg(tamano));
    return {};
}

const TurnoConfig* buscarTurno(const SolverConfig& c, const QString& nombre)
{
    for (const TurnoConfig& t : c.turnos.turnos)
        if (t.nombre == nombre) return &t;
    return nullptr;
}

/// V1. Estructura: la version se comprueba ANTES que las secciones y el JSON 2.0 trae todas las
/// secciones requeridas, incluida la de eventos (RF-1).
QString validarEstructura(const QJsonObject& obj)
{
    // La version manda: un 1.0 sin `eventos` se rechaza por version, no por «falta eventos».
    const QString version = obj.value(QLatin1String("version")).toString();
    const QString accionConfiguracion = QStringLiteral(
        "Carga un preset válido o guarda de nuevo la configuración.");
    if (version.isEmpty())
        return mensajeConAccion(
            QStringLiteral("La configuración no indica su versión. Debe ser la 2.0."),
            accionConfiguracion);
    if (version != QLatin1String("2.0"))
        return mensajeConAccion(
            QStringLiteral("La configuración usa la versión «%1», pero esta aplicación espera "
                           "la 2.0.").arg(version),
            accionConfiguracion);

    const QStringList requeridas = {QStringLiteral("version"),      QStringLiteral("dimensiones"),
                                    QStringLiteral("franja_horaria"), QStringLiteral("turnos"),
                                    QStringLiteral("eventos"),       QStringLiteral("planes"),
                                    QStringLiteral("cursos"),        QStringLiteral("profesores"),
                                    QStringLiteral("materias"),      QStringLiteral("aulas")};
    for (const QString& clave : requeridas)
        if (!obj.contains(clave))
            return mensajeConAccion(
                QStringLiteral("La configuración está incompleta: falta la sección «%1».")
                    .arg(clave),
                QStringLiteral("Carga un preset válido o guarda de nuevo la configuración."));

    // La duración, si está, debe ser un número entero de minutos: `35.5` se rechaza aquí,
    // citando el valor recibido, antes de que el parseo la convierta en 0 (RF-5, RNF-1).
    const QJsonObject franja = obj.value(QLatin1String("franja_horaria")).toObject();
    if (franja.contains(QLatin1String("duracion_minutos"))) {
        const QJsonValue duracion = franja.value(QLatin1String("duracion_minutos"));
        if (!duracion.isDouble() || duracion.toDouble() != std::floor(duracion.toDouble()))
            return mensajeConAccion(
                QStringLiteral("La duración de la hora académica debe ser un número entero de "
                               "minutos; se recibió «%1».")
                    .arg(duracion.toVariant().toString()),
                QStringLiteral("Carga un preset válido o guarda de nuevo la configuración."));
    }
    return {};
}

/// V2. Tipos/rangos + peso >= 0 + duracion_minutos en 30–90 (punto único de la 011).
QString validarTiposYRangos(const SolverConfig& c)
{
    const QString errorDuracion =
        duracion_horaria::errorDeRango(c.franja_horaria.duracion_minutos);
    if (!errorDuracion.isEmpty())
        return mensajeConAccion(
            errorDuracion,
            QStringLiteral("Ajusta la duración de la hora académica en Configuración → Avanzado."));
    for (const ProfesorSolverConfig& p : c.profesores)
        for (const MateriaSuplente& s : p.materias_suplente)
            if (s.peso < 0)
                return errorInterno(QStringLiteral(
                    "V2: peso negativo en una suplencia de '%1'.").arg(p.nombre));
    return {};
}

/// V2 (eventos). Forma y temporalidad de los eventos del turno (RF-5 de la 010) y encaje de
/// todos los turnos con la hora académica del contrato (RF-4, RF-5 de la 011).
///
/// Reutiliza las funciones puras de `calculo_eventos` —`errorDeEncaje`, `ventanaDePosicion`,
/// `eventoDentroDeVentana` y `haySolapeCronologico`— convirtiendo
/// `EventoConfig`/`TurnoConfig` a `EventoDTO`/`TurnoDTO`, de modo que la semántica es la misma
/// que la del servicio de turnos. Puro: no lee el reloj.
QString validarEventos(const SolverConfig& c)
{
    // 1. Forma de cada evento y referencia a su turno.
    for (const EventoConfig& e : c.eventos) {
        if (e.nombre.trimmed().isEmpty())
            return mensajeConAccion(
                QStringLiteral("El evento del turno «%1» que está en la posición %2 no tiene nombre.")
                    .arg(e.turno).arg(e.despues_de_slot),
                QStringLiteral("Ponle un nombre en Configuración → Turnos."));

        const TurnoConfig* turno = buscarTurno(c, e.turno);
        if (!turno)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» pertenece al turno «%2», que no existe.")
                    .arg(e.nombre, e.turno),
                QStringLiteral("Crea el turno o corrige el evento en Configuración → Turnos."));

        const int numSlots = turno->slot.size();
        if (e.despues_de_slot < 0 || e.despues_de_slot > numSlots)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» está en la posición %2; debe estar entre 0 y %3.")
                    .arg(e.nombre).arg(e.despues_de_slot).arg(numSlots),
                QStringLiteral("Ajusta la posición del evento en Configuración → Turnos."));

        if (e.orden < 1)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» tiene el orden %2; debe ser 1 o mayor.")
                    .arg(e.nombre).arg(e.orden),
                QStringLiteral("Corrige el orden del evento en Configuración → Turnos."));

        if (e.duracion <= 0)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» tiene una duración de %2 minutos; debe ser mayor que 0.")
                    .arg(e.nombre).arg(e.duracion),
                QStringLiteral("Indica una duración válida en Configuración → Turnos."));

        const bool hayInicio = !e.inicio.isEmpty();
        const bool hayFin    = !e.fin.isEmpty();
        if (hayInicio != hayFin)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» tiene solo una de sus horas: inicio «%2» y fin «%3».")
                    .arg(e.nombre, e.inicio, e.fin),
                QStringLiteral("Completa el inicio y el fin, o deja ambos vacíos."));

        if (!hayInicio)
            continue;

        const QTime inicio = QTime::fromString(e.inicio, FORMATO_HORA);
        const QTime fin    = QTime::fromString(e.fin, FORMATO_HORA);
        if (!inicio.isValid() || !fin.isValid())
            return mensajeConAccion(
                QStringLiteral("El evento «%1» tiene horas con formato inválido: inicio «%2» y fin «%3».")
                    .arg(e.nombre, e.inicio, e.fin),
                QStringLiteral("Usa el formato HH:mm, por ejemplo 07:00."));

        if (fin <= inicio)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» termina a las «%2», antes de empezar a las «%3».")
                    .arg(e.nombre, e.fin, e.inicio),
                QStringLiteral("Corrige el inicio y el fin del evento."));

        const int minutos = inicio.secsTo(fin) / 60;
        if (minutos != e.duracion)
            return mensajeConAccion(
                QStringLiteral("El evento «%1» dura %2 minutos, pero sus horas indican %3 minutos.")
                    .arg(e.nombre).arg(e.duracion).arg(minutos),
                QStringLiteral("Ajusta la duración o las horas para que coincidan."));
    }

    // 2. Temporalidad por turno: ventana del turno, ventana de la posición, cronología y solapes.
    for (const TurnoConfig& t : c.turnos.turnos) {
        TurnoDTO dto;
        dto.nombre   = t.nombre;
        dto.inicio   = QTime::fromString(t.inicio, FORMATO_HORA);
        dto.fin      = QTime::fromString(t.fin, FORMATO_HORA);
        dto.numSlots = t.slot.size();

        bool hayHoras = false;
        for (const EventoConfig& e : c.eventos) {
            if (e.turno != t.nombre)
                continue;
            EventoDTO evento;
            evento.nombre        = e.nombre;
            evento.despuesDeSlot = e.despues_de_slot;
            evento.orden         = e.orden;
            evento.duracion      = e.duracion;
            evento.inicio        = QTime::fromString(e.inicio, FORMATO_HORA);
            evento.fin           = QTime::fromString(e.fin, FORMATO_HORA);
            hayHoras = hayHoras || evento.inicio.isValid();
            dto.eventos.append(evento);
        }
        // Un evento con horario exige la ventana del turno: sin ella no hay rejilla que comprobar.
        if (hayHoras && (!dto.inicio.isValid() || !dto.fin.isValid()))
            return mensajeConAccion(
                QStringLiteral("El turno «%1» tiene eventos con horario, pero no una ventana "
                               "válida de inicio y fin (inicio «%2», fin «%3»).")
                    .arg(t.nombre, t.inicio, t.fin),
                QStringLiteral("Define el inicio y el fin del turno en Configuración → Turnos."));

        // Encaje con la hora académica del contrato, aunque el turno no tenga eventos (RF-4,
        // RF-5): `franjas × D + eventos ≤ ventana`, con turno, D y déficit en el mensaje.
        if (dto.inicio.isValid() && dto.fin.isValid()) {
            const QString errorEncaje =
                errorDeEncaje(dto, c.franja_horaria.duracion_minutos);
            if (!errorEncaje.isEmpty())
                return mensajeConAccion(
                    errorEncaje,
                    QStringLiteral("Revisa la duración de la hora académica y los turnos en "
                                   "Configuración."));
        }

        if (dto.eventos.isEmpty())
            continue;

        for (const EventoDTO& evento : dto.eventos) {
            if (!evento.inicio.isValid() || !evento.fin.isValid())
                continue;
            if (eventoDentroDeVentana(evento, dto, evento.despuesDeSlot,
                                      c.franja_horaria.duracion_minutos))
                continue;

            const QPair<QTime, QTime> ventana =
                ventanaDePosicion(dto, evento.despuesDeSlot,
                                  c.franja_horaria.duracion_minutos);
            return mensajeConAccion(
                QStringLiteral("El evento «%1» ocupa %2 y no cabe en la ventana de la posición "
                               "%3 (%4).")
                    .arg(evento.nombre, formatearIntervalo(evento.inicio, evento.fin))
                    .arg(evento.despuesDeSlot)
                    .arg(formatearIntervalo(ventana.first, ventana.second)),
                QStringLiteral("Ajusta la hora del evento o la duración de la franja."));
        }

        if (haySolapeCronologico(dto.eventos))
            return mensajeConAccion(
                QStringLiteral("Los eventos del turno «%1» se solapan o están en orden "
                               "cronológico invertido.").arg(t.nombre),
                QStringLiteral("Revisa sus horas en Configuración → Turnos."));
    }
    return {};
}

/// V3. Las dimensiones coinciden con los tamanos de las listas.
QString validarDimensiones(const SolverConfig& c)
{
    const DimensionesConfig& d = c.dimensiones;
    if (d.num_profesores != c.profesores.size())
        return errorInterno(QStringLiteral("V3: num_profesores no coincide."));
    if (d.num_materias   != c.materias.size())
        return errorInterno(QStringLiteral("V3: num_materias no coincide."));
    if (d.num_aulas      != c.aulas.size())
        return errorInterno(QStringLiteral("V3: num_aulas no coincide."));
    if (d.num_cursos     != c.cursos.size())
        return errorInterno(QStringLiteral("V3: num_cursos no coincide."));
    return {};
}

/// V4. Indices de materias en rango (planes y docentes).
QString validarIndicesMaterias(const SolverConfig& c)
{
    const int nM = c.materias.size();
    for (const PlanSolverConfig& plan : c.planes)
        for (const PlanMateriaConfig& m : plan.materias) {
            const QString e = validarIndice(m.materiaIDx, nM, QStringLiteral("V4 materia del plan"));
            if (!e.isEmpty()) return e;
        }
    const auto planExiste = [&c](const QString& plan) {
        if (plan.isEmpty())
            return true;
        for (const PlanSolverConfig& p : c.planes)
            if (p.codigo == plan)
                return true;
        return false;
    };

    for (const ProfesorSolverConfig& p : c.profesores) {
        for (int idx : p.materias_asignadas) {
            const QString e = validarIndice(idx, nM, QStringLiteral("V4 materia asignada"));
            if (!e.isEmpty()) return e;
        }
        for (const AsignacionMateria& a : p.materias_asignadas_plan) {
            const QString e = validarIndice(a.materiaIDx, nM,
                                            QStringLiteral("V4 materia asignada por plan"));
            if (!e.isEmpty()) return e;
            if (!planExiste(a.plan))
                return errorInterno(
                    QStringLiteral("V4: la materia asignada del docente «%1» referencia"
                                   " el plan «%2», que no está embebido.")
                        .arg(p.nombre, a.plan));
        }
        for (const MateriaSuplente& s : p.materias_suplente) {
            const QString e = validarIndice(s.materiaIDx, nM, QStringLiteral("V4 materia suplente"));
            if (!e.isEmpty()) return e;
            if (!planExiste(s.plan))
                return errorInterno(
                    QStringLiteral("V4: la materia suplente del docente «%1» referencia"
                                   " el plan «%2», que no está embebido.")
                        .arg(p.nombre, s.plan));
        }
    }
    return {};
}

/// V5. Indices de profesores en rango (sin referencias cruzadas hoy).
QString validarIndicesProfesores(const SolverConfig&) { return {}; }

/// V6. Indices de aulas en rango.
QString validarIndicesAulas(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos)
        if (cu.aula >= 0) {
            const QString e = validarIndice(cu.aula, c.aulas.size(), QStringLiteral("V6 aula de curso"));
            if (!e.isEmpty()) return e;
        }
    return {};
}

/// V7. El curso declara un turno y ese turno existe.
QString validarTurnosDeCursos(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        if (cu.turno.isEmpty())
            return mensajeConAccion(
                QStringLiteral("El curso %1 no tiene turno.").arg(cursoLegible(cu.anio, cu.seccion)),
                QStringLiteral("Elige Mañana o Tarde en la columna Turno de la tabla de cursos."));
        if (!buscarTurno(c, cu.turno))
            return mensajeConAccion(
                QStringLiteral("El turno «%1» del curso %2 no existe.")
                    .arg(cu.turno, cursoLegible(cu.anio, cu.seccion)),
                QStringLiteral("Elige un turno registrado en la tabla de cursos."));
    }
    return {};
}

/// V8. Con aula fija activa cada curso declara aula; inactiva, se ignora.
QString validarAulasDeCursos(const SolverConfig& c)
{
    if (!c.aula_fija) return {};
    for (const CursoSolverConfig& cu : c.cursos)
        if (cu.aula < 0)
            return mensajeConAccion(
                QStringLiteral("El curso %1 no tiene aula fija y el modo de aulas fijas está activo.")
                    .arg(cursoLegible(cu.anio, cu.seccion)),
                QStringLiteral("Asígnale un aula o pulsa «Completar aulas fijas»."));
    return {};
}

/// V9. num_estudiantes opcional: si esta presente (centinela -1 = ausente) debe ser positivo.
QString validarNumeroEstudiantes(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos)
        if (cu.num_estudiantes != -1 && cu.num_estudiantes <= 0)
            return mensajeConAccion(
                QStringLiteral("El curso %1 tiene un número de estudiantes no válido.")
                    .arg(cursoLegible(cu.anio, cu.seccion)),
                QStringLiteral("Indica un número de estudiantes mayor que 0."));
    return {};
}

/// Coherencia de datos (RF-11): si `horas_requeridas` esta presente (centinela -1 = ausente),
/// `horas_aula` no debe superarla. Es un chequeo del dato de dominio, no una regla del solver.
QString validarCoherenciaHoras(const SolverConfig& c)
{
    for (const ProfesorSolverConfig& p : c.profesores)
        if (p.horas_requeridas != -1 && p.horas_aula > p.horas_requeridas)
            return QStringLiteral("El docente '%1' tiene horas_aula (%2) mayor que horas_requeridas (%3).")
                .arg(p.nombre).arg(p.horas_aula).arg(p.horas_requeridas);
    return {};
}

/// V10. Curso con plan y materias; docente con materias.
QString validarListasNoVacias(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        if (cu.plan.isEmpty())
            return mensajeConAccion(
                QStringLiteral("El curso %1 no tiene plan de estudio.")
                    .arg(cursoLegible(cu.anio, cu.seccion)),
                QStringLiteral("Asígnale un plan en la tabla de cursos."));
        if (materiasDelCurso(c, cu).isEmpty())
            return mensajeConAccion(
                QStringLiteral("El curso %1 usa el plan «%2», pero ese plan no tiene materias "
                               "para %3.º año.")
                    .arg(cursoLegible(cu.anio, cu.seccion), cu.plan)
                    .arg(cu.anio),
                QStringLiteral("Revisa el plan de estudio y añade materias para ese año."));
    }
    for (const ProfesorSolverConfig& p : c.profesores)
        if (p.materias_asignadas.isEmpty() && p.materias_asignadas_plan.isEmpty()
            && p.materias_suplente.isEmpty())
            return mensajeConAccion(
                QStringLiteral("El docente «%1» no tiene materias asignadas.").arg(p.nombre),
                QStringLiteral("Asígnale al menos una materia para que pueda participar."));
    return {};
}

/// V11. Cada curso referencia exactamente un plan existente.
QString validarUnPlanPorCurso(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        int coincidencias = 0;
        for (const PlanSolverConfig& plan : c.planes)
            if (plan.codigo == cu.plan) ++coincidencias;
        if (coincidencias != 1)
            return mensajeConAccion(
                QStringLiteral("El curso %1 tiene un plan de estudio no válido: «%2».")
                    .arg(cursoLegible(cu.anio, cu.seccion), cu.plan),
                QStringLiteral("Asígnale un plan registrado en la tabla de cursos."));
    }
    return {};
}

/// V12. Disponibilidad dentro de dias y slots declarados.
QString validarDisponibilidad(const SolverConfig& c)
{
    for (const ProfesorSolverConfig& p : c.profesores)
        for (const Disponibilidad& d : p.disponibilidad) {
            if (d.dia < 0 || d.dia >= c.dimensiones.num_dias)
                return mensajeConAccion(
                    QStringLiteral("La disponibilidad del docente «%1» tiene un día fuera de la "
                                   "semana configurada.").arg(p.nombre),
                    QStringLiteral("Revisa su disponibilidad o los días de la generación."));
            for (int slot : d.slot)
                if (slot < 0 || slot >= c.dimensiones.num_slots_dia)
                    return mensajeConAccion(
                        QStringLiteral("La disponibilidad del docente «%1» tiene una franja fuera "
                                       "de la rejilla configurada.").arg(p.nombre),
                        QStringLiteral("Revisa su disponibilidad o las franjas por día."));
        }
    return {};
}

/// V13. Cada materia-curso tiene al menos un candidato elegible.
/// Exige, para cada par (curso, materia) derivado del plan, un docente que opte por la materia
/// (titular o suplente), respete plan y año y tenga disponibilidad que SOLAPE con las franjas del
/// turno declarado del curso. Evalúa sobre los contratos, antes de resolver; no exige capacidad.
QString validarCandidatosElegibles(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        const QString curso = cursoLegible(cu.anio, cu.seccion);
        for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu)) {
            const QString materia = nombreMateria(c, mc.materiaIDx);

            QStringList optan;
            QStringList otroPlan;
            QStringList otroAnio;
            QStringList otroTurno;
            QStringList sinDisponibilidad;
            QMap<QString, QString> turnoPorDocente;
            bool hay = false;

            for (const ProfesorSolverConfig& p : c.profesores) {
                if (!docenteOptaPorMateria(p, cu.plan, mc.materiaIDx))
                    continue;

                optan << p.nombre;
                turnoPorDocente.insert(p.nombre, p.turno);

                if (!p.plan.isEmpty() && p.plan != cu.plan) {
                    otroPlan << p.nombre;
                    continue;
                }
                if (!p.anios.isEmpty() && !p.anios.contains(cu.anio)) {
                    otroAnio << p.nombre;
                    continue;
                }

                bool tieneHueco = false;
                for (int dia = 0; dia < c.dimensiones.num_dias && !tieneHueco; ++dia)
                    tieneHueco = !slotsDisponibles(c, cu, p, dia).isEmpty();
                if (tieneHueco) {
                    hay = true;
                    break;
                }

                if (!p.turno.isEmpty() && !turnosSeSolapan(c, p.turno, cu.turno))
                    otroTurno << QStringLiteral("%1 (%2)").arg(p.nombre, p.turno);
                else
                    sinDisponibilidad << p.nombre;
            }

            if (hay)
                continue;

            const QString contexto =
                QStringLiteral("El curso %1 (%2, plan %3) necesita la materia «%4».")
                    .arg(curso,
                         cu.turno.isEmpty() ? QStringLiteral("sin turno") : cu.turno,
                         cu.plan.isEmpty() ? QStringLiteral("sin plan") : cu.plan,
                         materia);

            QString problema;
            QString accion =
                QStringLiteral("Revisa las asignaciones y la disponibilidad de esos docentes.");

            if (optan.isEmpty()) {
                problema = contexto + QStringLiteral(
                    " Ningún docente la tiene asignada en ese plan.");
                accion = QStringLiteral(
                    "Asígnala a un docente titular o suplente desde Docentes.");
            } else if (optan.size() == 1 && otroPlan.isEmpty() && otroAnio.isEmpty()
                       && otroTurno.size() == 1 && sinDisponibilidad.isEmpty()) {
                problema = contexto + QStringLiteral(
                    " Solo la tiene %1, que trabaja en %2 y no tiene disponibilidad en %3.")
                    .arg(optan.first(),
                         turnoPorDocente.value(optan.first()),
                         cu.turno);
                accion = QStringLiteral(
                    "Asigna otro docente con disponibilidad en %1 o cambia el turno del curso.")
                    .arg(cu.turno);
            } else if (optan.size() == 1 && sinDisponibilidad.size() == 1
                       && otroPlan.isEmpty() && otroAnio.isEmpty() && otroTurno.isEmpty()) {
                problema = contexto + QStringLiteral(
                    " Solo la tiene %1, pero no tiene disponibilidad en las franjas del turno %2.")
                    .arg(optan.first(), cu.turno);
                accion = QStringLiteral(
                    "Asigna otro docente con disponibilidad en %1 o cambia el turno del curso.")
                    .arg(cu.turno);
            } else {
                QStringList razones;
                if (!otroPlan.isEmpty()) {
                    razones << QStringLiteral("%1 %2 en otro plan.")
                        .arg(listaNombres(otroPlan),
                             otroPlan.size() == 1 ? QStringLiteral("la tiene")
                                                  : QStringLiteral("la tienen"));
                }
                if (!otroAnio.isEmpty()) {
                    razones << QStringLiteral("%1 %2, pero no para %3.º año.")
                        .arg(listaNombres(otroAnio),
                             otroAnio.size() == 1 ? QStringLiteral("la tiene")
                                                  : QStringLiteral("la tienen"))
                        .arg(cu.anio);
                }
                if (!otroTurno.isEmpty()) {
                    razones << QStringLiteral("%1 %2 en otro turno.")
                        .arg(listaNombres(otroTurno),
                             otroTurno.size() == 1 ? QStringLiteral("trabaja")
                                                   : QStringLiteral("trabajan"));
                }
                if (!sinDisponibilidad.isEmpty()) {
                    razones << QStringLiteral("%1 %2 disponibilidad en las franjas del turno %3.")
                        .arg(listaNombres(sinDisponibilidad),
                             sinDisponibilidad.size() == 1 ? QStringLiteral("no tiene")
                                                           : QStringLiteral("no tienen"),
                             cu.turno);
                }
                if (razones.isEmpty())
                    razones << QStringLiteral("Ninguno cumple las condiciones del curso.");

                problema = contexto + QStringLiteral("\n\n") + razones.join(QStringLiteral("\n"));
                if (!sinDisponibilidad.isEmpty() || !otroTurno.isEmpty()) {
                    accion = QStringLiteral(
                        "Asigna otro docente con disponibilidad en %1 o cambia el turno del curso.")
                        .arg(cu.turno);
                } else if (!otroPlan.isEmpty()) {
                    accion = QStringLiteral("Asígnala en el plan %1.").arg(cu.plan);
                } else if (!otroAnio.isEmpty()) {
                    accion = QStringLiteral(
                        "Asígnala a un docente que pueda dar clases en %1.º año.").arg(cu.anio);
                }
            }

            return mensajeConAccion(problema, accion);
        }
    }
    return {};
}

/// V20. Carga forzada de un docente: si es el ÚNICO candidato elegible de una o varias
/// materias-curso, la suma de sus bloques no puede superar las franjas reales en las que
/// puede dar clase. Es una condición necesaria (una clase por franja): no compara contra
/// `horas_aula`, porque el exceso de horas es blando y no hace infactible el modelo.
QString validarCargaDocente(const SolverConfig& c)
{
    using CursoMateria = QPair<int, PlanMateriaConfig>;
    QVector<QVector<CursoMateria>> forzadas(c.profesores.size());

    for (int ci = 0; ci < c.cursos.size(); ++ci) {
        const CursoSolverConfig& cu = c.cursos[ci];
        for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu)) {
            int unico = -1;
            int elegibles = 0;
            for (int pi = 0; pi < c.profesores.size(); ++pi) {
                if (!docenteCandidatoElegible(c, cu, c.profesores[pi], mc.materiaIDx))
                    continue;
                ++elegibles;
                unico = pi;
            }
            if (elegibles == 1)
                forzadas[unico].append(CursoMateria(ci, mc));
        }
    }

    QStringList avisos;
    for (int pi = 0; pi < c.profesores.size(); ++pi) {
        if (forzadas[pi].isEmpty())
            continue;

        const ProfesorSolverConfig& p = c.profesores[pi];
        int bloquesForzados = 0;
        QStringList materias;
        QStringList planes;
        QSet<FranjaSemana> franjas;

        for (const CursoMateria& par : forzadas[pi]) {
            const CursoSolverConfig& cu = c.cursos[par.first];
            const PlanMateriaConfig& mc = par.second;
            bloquesForzados += bloques(mc.horasSemanales, c.franja_horaria.duracion_minutos);

            const QString materia = nombreMateria(c, mc.materiaIDx);
            if (!materias.contains(materia))
                materias << materia;
            if (!cu.plan.isEmpty() && !planes.contains(cu.plan))
                planes << cu.plan;

            for (int dia = 0; dia < c.dimensiones.num_dias; ++dia)
                for (int slot : slotsDisponibles(c, cu, p, dia))
                    franjas.insert(FranjaSemana{dia, slot});
        }

        if (bloquesForzados <= franjas.size())
            continue;

        QString lugar;
        if (planes.size() == 1)
            lugar = QStringLiteral(" en el plan %1").arg(planes.first());
        else if (!planes.isEmpty())
            lugar = QStringLiteral(" en los planes %1").arg(listaNombres(planes));

        avisos << QStringLiteral(
                      "• «%1» (%2) es el único que puede dar %3%4: suma %5 bloques y solo "
                      "tiene %6 franjas disponibles.")
                      .arg(p.nombre,
                           p.turno.isEmpty() ? QStringLiteral("sin turno") : p.turno,
                           listaNombres(materias),
                           lugar)
                      .arg(bloquesForzados)
                      .arg(franjas.size());
    }

    if (avisos.isEmpty())
        return {};

    return mensajeConAccion(
        QStringLiteral("Hay docentes con más horas que franjas disponibles en su turno:\n\n%1")
            .arg(avisos.join(QLatin1Char('\n'))),
        QStringLiteral("Asigna parte de esas materias a otro docente del mismo turno o cambia el "
                       "turno de algún curso."));
}

/// V21. Capacidad semanal del turno: la demanda de bloques de sus cursos no puede superar la
/// suma de franjas en que los docentes pueden dar clase dentro de ese turno. Es una condición
/// necesaria y barata; no descuenta planes ni materias, así que solo puede dar falsos negativos.
QString validarCapacidadTurno(const SolverConfig& c)
{
    QStringList turnos;
    for (const CursoSolverConfig& cu : c.cursos)
        if (!cu.turno.isEmpty() && !turnos.contains(cu.turno))
            turnos << cu.turno;

    QStringList avisos;
    for (const QString& turno : turnos) {
        const CursoSolverConfig* representante = nullptr;
        int demanda = 0;
        for (const CursoSolverConfig& cu : c.cursos) {
            if (cu.turno != turno)
                continue;
            if (!representante)
                representante = &cu;
            for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu))
                demanda += bloques(mc.horasSemanales, c.franja_horaria.duracion_minutos);
        }
        if (!representante || demanda == 0)
            continue;

        int capacidad = 0;
        for (const ProfesorSolverConfig& p : c.profesores) {
            QSet<FranjaSemana> franjas;
            for (int dia = 0; dia < c.dimensiones.num_dias; ++dia)
                for (int slot : slotsDisponibles(c, *representante, p, dia))
                    franjas.insert(FranjaSemana{dia, slot});
            capacidad += franjas.size();
        }

        if (demanda <= capacidad)
            continue;

        avisos << QStringLiteral(
                      "• El turno «%1» necesita %2 bloques semanales y los docentes disponibles "
                      "solo ofrecen %3 franjas en ese turno.")
                      .arg(turno)
                      .arg(demanda)
                      .arg(capacidad);
    }

    if (avisos.isEmpty())
        return {};

    return mensajeConAccion(
        QStringLiteral("La capacidad semanal de los docentes no alcanza para todos los cursos de "
                       "un turno:\n\n%1")
            .arg(avisos.join(QLatin1Char('\n'))),
        QStringLiteral("Añade docentes con disponibilidad en ese turno, reduce las horas de sus "
                       "cursos o cambia algún curso de turno."));
}

/// V22. Aulas fijas compartidas: dos o más cursos del mismo turno no pueden tener la misma
/// aula de referencia si la suma de sus bloques de ese tipo supera las franjas del turno.
/// Solo cuentan las materias cuyo tipo coincide con el del aula de referencia; las clases
/// de otros tipos se desplazan y no consumen esa aula. Es una condición necesaria.
QString validarAulasFijasCompartidas(const SolverConfig& c)
{
    if (!c.aula_fija)
        return {};

    struct Grupo {
        QString turno;
        int aula = -1;
        QVector<int> cursos;
        int demanda = 0;
        int franjas = 0;
    };
    QMap<QPair<QString, int>, Grupo> grupos;

    for (int ci = 0; ci < c.cursos.size(); ++ci) {
        const CursoSolverConfig& cu = c.cursos[ci];
        if (cu.turno.isEmpty() || cu.aula < 0 || cu.aula >= c.aulas.size())
            continue;

        const QString claveRef = claveTipo(c.aulas[cu.aula].tipo);
        if (claveRef.isEmpty())
            continue;

        const QPair<QString, int> clave{cu.turno, cu.aula};
        Grupo& grupo = grupos[clave];
        grupo.turno = cu.turno;
        grupo.aula = cu.aula;
        grupo.cursos.append(ci);
        grupo.franjas = franjasSemanales(c, cu);

        for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu)) {
            if (mc.materiaIDx < 0 || mc.materiaIDx >= c.materias.size())
                continue;
            if (claveTipo(c.materias[mc.materiaIDx].tipo) != claveRef)
                continue;
            grupo.demanda += bloques(mc.horasSemanales, c.franja_horaria.duracion_minutos);
        }
    }

    QStringList avisos;
    for (auto it = grupos.constBegin(); it != grupos.constEnd(); ++it) {
        const Grupo& g = it.value();
        if (g.cursos.size() < 2 || g.demanda <= g.franjas)
            continue;

        QStringList nombres;
        for (int ci : g.cursos)
            nombres << cursoLegible(c.cursos[ci].anio, c.cursos[ci].seccion);

        avisos << QStringLiteral(
                      "• El aula «%1» (%2) es la referencia de %3: juntos necesitan %4 bloques "
                      "de «%5» y solo hay %6 franjas.")
                      .arg(c.aulas[g.aula].nombre,
                           g.turno,
                           listaNombres(nombres))
                      .arg(g.demanda)
                      .arg(c.aulas[g.aula].tipo)
                      .arg(g.franjas);
    }

    if (avisos.isEmpty())
        return {};

    return mensajeConAccion(
        QStringLiteral("Hay aulas fijas compartidas por varios cursos en el mismo turno:\n\n%1")
            .arg(avisos.join(QLatin1Char('\n'))),
        QStringLiteral("Asigna aulas fijas distintas a esos cursos o desactiva el uso de aulas "
                       "fijas."));
}

/// V14. Suma de bloques del curso <= n_dias * franjas del turno.
QString validarFranjasUtiles(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        const TurnoConfig* turno = buscarTurno(c, cu.turno);
        if (!turno) continue;
        int totalBloques = 0;
        for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu))
            totalBloques += bloques(mc.horasSemanales, c.franja_horaria.duracion_minutos);
        const int franjasUtiles = c.dimensiones.num_dias * turno->slot.size();
        if (totalBloques > franjasUtiles)
            return mensajeConAccion(
                QStringLiteral("El curso %1 necesita %2 bloques semanales y su turno «%3» solo "
                               "tiene %4 franjas.")
                    .arg(cursoLegible(cu.anio, cu.seccion))
                    .arg(totalBloques)
                    .arg(cu.turno)
                    .arg(franjasUtiles),
                QStringLiteral("Reduce horas de alguna materia o añade franjas al turno."));
    }
    return {};
}

/// V15. Modo de aulas moviles exige que el centro tenga aulas.
QString validarAulasMoviles(const SolverConfig& c)
{
    if (!c.aula_fija && c.aulas.isEmpty())
        return mensajeConAccion(
            QStringLiteral("El modo de aulas móviles está activo, pero no hay aulas registradas."),
            QStringLiteral("Crea al menos un aula o activa el modo de aula fija."));
    return {};
}

/// V16. Toda aula y toda materia declaran un tipo no vacio (RF-5 de la 010).
///
/// No se completa ningun tipo por defecto: una configuracion sin tipos se rechaza nombrando la
/// entidad. Orden determinista: aulas y despues materias, en el orden de la configuracion.
QString validarTiposDeclarados(const SolverConfig& c)
{
    for (const AulaSolverConfig& a : c.aulas)
        if (a.tipo.trimmed().isEmpty())
            return mensajeConAccion(
                QStringLiteral("El aula «%1» no tiene tipo de aula.").arg(a.nombre),
                QStringLiteral("Asígnale un tipo en la pantalla de Aulas."));

    for (const MateriaSolverConfig& m : c.materias)
        if (m.tipo.trimmed().isEmpty())
            return mensajeConAccion(
                QStringLiteral("La materia «%1» no tiene tipo de aula requerido.").arg(m.nombre),
                QStringLiteral("Asígnale un tipo en la pantalla de Asignaturas."));
    return {};
}

/// V17. El tipo requerido por cada materia de un curso tiene al menos un aula en el centro
/// (comparacion por `claveTipo`), en los DOS modos de aula (RF-5 de la 010).
///
/// No se rechaza por un tipo declarado que ninguna materia requiera. Un tipo vacio lo rechaza
/// antes V16, y un indice de materia fuera de rango lo rechaza antes V4.
QString validarTiposConAulas(const SolverConfig& c)
{
    for (const CursoSolverConfig& cu : c.cursos) {
        for (const PlanMateriaConfig& mc : materiasDelCurso(c, cu)) {
            if (mc.materiaIDx < 0 || mc.materiaIDx >= c.materias.size())
                continue;   // V4 ya lo rechaza; aqui solo se evita leer fuera de rango

            const MateriaSolverConfig& materia = c.materias[mc.materiaIDx];
            const QString claveRequerida = claveTipo(materia.tipo);
            if (claveRequerida.isEmpty())
                continue;   // V16 ya lo rechaza

            bool hayAula = false;
            for (const AulaSolverConfig& aula : c.aulas)
                if (claveTipo(aula.tipo) == claveRequerida) {
                    hayAula = true;
                    break;
                }

            if (!hayAula)
                return mensajeConAccion(
                    QStringLiteral("La materia «%1» del curso %2 requiere un aula de tipo «%3», "
                                   "pero no hay ninguna registrada.")
                        .arg(materia.nombre, cursoLegible(cu.anio, cu.seccion), materia.tipo),
                    QStringLiteral("Crea un aula de ese tipo o cambia el tipo requerido por la "
                                   "materia."));
        }
    }
    return {};
}

/// V18. El aula de referencia de cada curso es del tipo general/ordinario del centro (RF-3, RF-5).
///
/// El tipo general es una convencion fija de nombre (`tipoGeneralAula()`), comparada con
/// `claveTipo`: no hay columna, seccion del contrato ni consulta a la base. El mensaje nombra la
/// convencion y la accion doble (asignar un aula del tipo general y comprobar que la base es
/// valida). Solo aplica con el modo de aula fija; con aulas moviles la referencia se ignora (V8).
/// Un indice fuera de rango lo rechaza antes V6 y una referencia ausente, V8.
QString validarReferenciaGeneral(const SolverConfig& c)
{
    if (!c.aula_fija)
        return {};   // modo movil: el aula del curso se ignora (V8)

    const QString claveGeneral = claveTipo(tipoGeneralAula());
    for (const CursoSolverConfig& cu : c.cursos) {
        if (cu.aula < 0 || cu.aula >= c.aulas.size())
            continue;   // V6/V8 ya lo rechazan; aqui solo se evita leer fuera de rango

        const AulaSolverConfig& aula = c.aulas[cu.aula];
        if (claveTipo(aula.tipo) == claveGeneral)
            continue;

        return mensajeConAccion(
            QStringLiteral("El aula fija del curso %1 es «%2», de tipo «%3», pero debe ser del "
                           "tipo general «%4».")
                .arg(cursoLegible(cu.anio, cu.seccion),
                     aula.nombre,
                     aula.tipo.trimmed(),
                     tipoGeneralAula()),
            QStringLiteral("Asigna al curso un aula del tipo general."));
    }
    return {};
}

/// V19. Preferencias ya proyectadas: forma y referencias (RF-7 de la 013).
///
/// Informa el PRIMER defecto en el orden docente → día → franja → sentido, citando el valor
/// recibido y el rango admitido. No comprueba rangos de reloj, coherencia con el turno, el plan
/// o los años, ni solapes: la sección llega ya proyectada y esas reglas son de la proyección y
/// de la validación de la 012 al persistir.
QString validarPreferencias(const SolverConfig& c)
{
    const int numProfesores = c.profesores.size();
    const int numDias       = c.dimensiones.num_dias;
    const int numSlotsDia   = c.dimensiones.num_slots_dia;

    for (int i = 0; i < c.preferencias.size(); ++i) {
        const PreferenciaSolverConfig& p = c.preferencias[i];
        const int numero = i + 1;

        const QString docente = (p.docente >= 0 && p.docente < numProfesores)
                                    ? c.profesores[p.docente].nombre
                                    : QStringLiteral("índice %1").arg(p.docente);

        if (p.docente < 0 || p.docente >= numProfesores)
            return mensajeConAccion(
                QStringLiteral("La preferencia %1 hace referencia al docente %2, que no existe "
                               "en la generación.").arg(numero).arg(p.docente),
                QStringLiteral("Vuelve a cargar la configuración o revisa las preferencias de "
                               "los docentes."));

        if (p.dia < 0 || p.dia >= numDias)
            return mensajeConAccion(
                QStringLiteral("La preferencia %1 del docente «%2» tiene el día %3, fuera de "
                               "la semana configurada.").arg(numero).arg(docente).arg(p.dia),
                QStringLiteral("Revisa sus preferencias o los días de la generación."));

        for (int slot : p.slot)
            if (slot < 0 || slot >= numSlotsDia)
                return mensajeConAccion(
                    QStringLiteral("La preferencia %1 del docente «%2» tiene la franja %3, "
                                   "fuera de la rejilla configurada.")
                        .arg(numero).arg(docente).arg(slot),
                    QStringLiteral("Revisa sus preferencias o las franjas por día."));

        if (p.sentido != QLatin1String("preferida") && p.sentido != QLatin1String("evitada"))
            return mensajeConAccion(
                QStringLiteral("La preferencia %1 del docente «%2» tiene un sentido no válido: "
                               "«%3».").arg(numero).arg(docente).arg(p.sentido),
                QStringLiteral("Usa «preferida» o «evitada»."));
    }
    return {};
}

} // namespace

Resultado<SolverConfig> SolverConfig::fromJson(const QJsonObject& obj)
{
    SolverConfig config;
    config.version        = leerTexto(obj, "version");
    config.aula_fija      = obj.contains(QLatin1String("aula_fija"))
                                ? obj.value(QLatin1String("aula_fija")).toBool(true)
                                : true;
    config.dimensiones    = parsearDimensiones(obj["dimensiones"].toObject());
    config.franja_horaria = parsearFranjaHoraria(obj["franja_horaria"].toObject());
    config.turnos         = parsearTurnos(obj["turnos"].toObject());
    config.eventos        = parsearEventos(obj["eventos"].toArray());
    config.planes         = parsearPlanes(obj["planes"].toArray());
    config.cursos         = parsearCursos(obj["cursos"].toArray());
    config.profesores     = parsearProfesores(obj["profesores"].toArray());
    config.preferencias   = parsearPreferencias(obj["preferencias"].toArray());
    config.materias       = parsearMaterias(obj["materias"].toArray());
    config.aulas          = parsearAulas(obj["aulas"].toArray());

    const QString v1 = validarEstructura(obj);
    if (!v1.isEmpty())
        return Resultado<SolverConfig>::error(v1);

    const QStringList errores = {
        validarTiposYRangos(config),       validarEventos(config),
        validarDimensiones(config),        validarIndicesMaterias(config),
        validarIndicesProfesores(config),  validarIndicesAulas(config),      validarTurnosDeCursos(config),
        validarAulasDeCursos(config),      validarNumeroEstudiantes(config), validarListasNoVacias(config),
        validarUnPlanPorCurso(config),     validarDisponibilidad(config),    validarCoherenciaHoras(config),
        validarCandidatosElegibles(config), validarFranjasUtiles(config),    validarAulasMoviles(config),
        validarCargaDocente(config),        validarCapacidadTurno(config),
        validarAulasFijasCompartidas(config),
        validarTiposDeclarados(config),    validarTiposConAulas(config),
        validarReferenciaGeneral(config),  validarPreferencias(config)};
    for (const QString& error : errores)
        if (!error.isEmpty())
            return Resultado<SolverConfig>::error(error);

    return Resultado<SolverConfig>::exito(config);
}

QJsonObject SolverConfig::toJson() const
{
    QJsonObject obj;
    // Al PRODUCIR/serializar se sella SIEMPRE la version 2.0 (nunca vacio ni 1.0). La LECTURA
    // rechaza ausente, 1.0 o no reconocida (RF-1, RF-2).
    obj["version"]        = QStringLiteral("2.0");
    obj["aula_fija"]      = aula_fija;
    obj["dimensiones"]    = aJson(dimensiones);
    obj["franja_horaria"] = aJson(franja_horaria);
    obj["turnos"]         = aJson(turnos);
    obj["eventos"]        = aJson(eventos);
    obj["planes"]         = aJson(planes);
    obj["cursos"]         = aJson(cursos);
    obj["profesores"]     = aJson(profesores);
    // La sección es OPCIONAL y se OMITE vacía (013, RF-2): sin preferencias el JSON es el
    // mismo que producía el contrato antes de la 013 y el preset no gana una sección hueca.
    if (!preferencias.isEmpty())
        obj["preferencias"] = aJson(preferencias);
    obj["materias"]       = aJson(materias);
    obj["aulas"]          = aJson(aulas);
    return obj;
}
