#include "backend/services/ConstructorEntradaSolver.hpp"

#include "backend/services/ServicioCursos.hpp"
#include "backend/services/duracion_horaria.hpp"
#include "backend/services/proyeccion_preferencias.hpp"

#include <QTime>
#include <QVector>

namespace
{
    /// Índice del aula con `id` en `aulas`, o -1 si no está.
    int indiceAula(const QVector<AulaDTO>& aulas, int id)
    {
        for (int i = 0; i < aulas.size(); ++i)
            if (aulas[i].id == id)
                return i;
        return -1;
    }

    /// Índice de la materia con `id` en el pool global, o -1 si no está.
    int indiceMateria(const QVector<MateriaDTO>& materias, int id)
    {
        for (int i = 0; i < materias.size(); ++i)
            if (materias[i].id == id)
                return i;
        return -1;
    }

    /// Indice de la materia con ese `nombre` en el pool global, o -1.
    int indiceMateriaPorNombre(const QVector<MateriaDTO>& materias, const QString& nombre)
    {
        for (int i = 0; i < materias.size(); ++i)
            if (materias[i].nombre == nombre)
                return i;
        return -1;
    }

    /// Curso del preset casado por identidad (anio+seccion), o nullptr.
    const CursoSolverConfig* parametrosDeCurso(const SolverConfig& parametros,
                                               int anio, const QString& seccion)
    {
        for (const CursoSolverConfig& c : parametros.cursos)
            if (c.anio == anio && c.seccion == seccion)
                return &c;
        return nullptr;
    }

    /// Plan compuesto del dominio con ese codigo, o nullptr.
    const PlanEstudio* planPorCodigo(const QVector<PlanEstudio>& planes, const QString& codigo)
    {
        for (const PlanEstudio& p : planes)
            if (p.codigo == codigo)
                return &p;
        return nullptr;
    }

    /// Id del docente con `nombre`, o cadena vacía. Se usa para casar el preset.
    const ProfesorSolverConfig* parametrosDeDocente(const SolverConfig& parametros,
                                                    const QString& nombre)
    {
        for (const ProfesorSolverConfig& p : parametros.profesores)
            if (p.nombre == nombre)
                return &p;
        return nullptr;
    }
} // namespace

Resultado<EntradaConstruida> construirEntradaCompleta(const DatosDominio& datos,
                                                      const SolverConfig& parametros,
                                                      int duracionMinutos,
                                                      const QDateTime& ahora)
{
    // 1. Tipos obligatorios (RF-1). Orden determinista: aulas y luego materias, en el orden de la
    //    instantánea; el primer defecto detiene la construcción y no se emite JSON.
    for (const AulaDTO& a : datos.aulas)
        if (a.tipoAula.trimmed().isEmpty())
            return Resultado<EntradaConstruida>::error(
                QStringLiteral("El aula «%1» no tiene tipo de aula. Asígnelo en el catálogo de "
                               "tipos antes de generar el horario.")
                    .arg(a.nombre));

    for (const MateriaDTO& m : datos.materias)
        if (m.tipoAula.trimmed().isEmpty())
            return Resultado<EntradaConstruida>::error(
                QStringLiteral("La materia «%1» no tiene tipo de aula requerido. Asígnelo antes "
                               "de generar el horario.")
                    .arg(m.nombre));

    const QVector<TurnoProyectado> turnosOrdenados = ordenarTurnos(datos.turnos);

    SolverConfig salida;

    // Parametros del solver que no son entidad. La entrada es SIEMPRE del contrato 2.0: la
    // version no se copia del preset (RF-1).
    salida.version        = QStringLiteral("2.0");
    salida.aula_fija      = parametros.aula_fija;      // modo GLOBAL (del preset)
    salida.franja_horaria = parametros.franja_horaria;

    // La duración de la hora académica manda: el campo del preset es derivado y se
    // sobrescribe SIEMPRE, antes de validar (RF-3, RF-5).
    salida.franja_horaria.duracion_minutos = duracionMinutos;

    // Se valida DESPUÉS de la sobrescritura: un preset con 0, 5 o 45 no bloquea, pero una D
    // recibida fuera de 30–90 falla sin emitir JSON (mismo punto único que el contrato).
    const QString errorDuracion = duracion_horaria::errorDeRango(duracionMinutos);
    if (!errorDuracion.isEmpty())
        return Resultado<EntradaConstruida>::error(errorDuracion);

    // Materias: pool global en el orden de la instantánea; el tipo viaja por su nombre.
    for (const MateriaDTO& m : datos.materias)
        salida.materias.append(MateriaSolverConfig{m.nombre, m.tipoAula});

    // Aulas: el tipo de aula sale de los datos, sin valor por defecto.
    for (const AulaDTO& a : datos.aulas)
    {
        AulaSolverConfig aula;
        aula.nombre    = a.nombre;
        aula.tipo      = a.tipoAula;
        aula.capacidad = a.capacidad;
        salida.aulas.append(aula);
    }

    // Turnos: slots absolutos por orden de inicio + ventana del turno para V2.
    for (const TurnoProyectado& t : turnosOrdenados)
    {
        TurnoConfig turno;
        turno.nombre = t.nombre;
        for (int k = 0; k < t.numSlots; ++k)
            turno.slot.append(t.offset + k);
        turno.inicio = t.inicio.isValid() ? t.inicio.toString(QStringLiteral("HH:mm")) : QString();
        turno.fin    = t.fin.isValid() ? t.fin.toString(QStringLiteral("HH:mm")) : QString();
        salida.turnos.turnos.append(turno);
    }

    // Eventos del turno (contrato 2.0): una entrada por evento, sin identidad.
    for (const TurnoDTO& t : datos.turnos)
    {
        for (const EventoDTO& evento : t.eventos)
        {
            EventoConfig config;
            config.nombre          = evento.nombre;
            config.turno           = t.nombre;
            config.despues_de_slot = evento.despuesDeSlot;
            config.orden           = evento.orden;
            config.duracion        = evento.duracion;
            config.inicio          = evento.inicio.isValid()
                                         ? evento.inicio.toString(QStringLiteral("HH:mm"))
                                         : QString();
            config.fin             = evento.fin.isValid()
                                         ? evento.fin.toString(QStringLiteral("HH:mm"))
                                         : QString();
            salida.eventos.append(config);
        }
    }

    // Cursos: de la BD (anio/seccion/turno/aula); del preset (plan/num_estudiantes).
    for (const CursoDTO& c : datos.cursos)
    {
        CursoSolverConfig curso;
        curso.anio    = c.anio;
        curso.seccion = c.seccion;
        curso.turno   = c.turno;   // base (spec 005 I1); el preset puede sobrescribirlo
        if (const CursoSolverConfig* pc = parametrosDeCurso(parametros, c.anio, c.seccion))
        {
            curso.plan            = pc->plan;
            curso.num_estudiantes = pc->num_estudiantes;
            // El turno del curso puede aportarse desde el preset (guía de datos de
            // prueba del frontend, §4: los cursos del centro se siembran sin turno).
            // Si el preset no lo declara, se conserva el de la base (spec 005 I1).
            if (!pc->turno.isEmpty())
                curso.turno = pc->turno;
        }
        // Aula: indice en modo fijo; -1 en modo movil (la decide el solver).
        curso.aula = salida.aula_fija ? indiceAula(datos.aulas, c.aula) : -1;
        salida.cursos.append(curso);
    }

    // Profesores: entidad del dominio + parámetros del solver casados por nombre.
    for (const ProfesorDTO& d : datos.docentes)
    {
        ProfesorSolverConfig prof;
        prof.nombre = d.nombre;

        if (const ProfesorSolverConfig* p = parametrosDeDocente(parametros, d.nombre))
        {
            prof.horas_requeridas = p->horas_requeridas;
            prof.horas_aula       = p->horas_aula;
            prof.turno            = p->turno;
            prof.plan             = p->plan;
            prof.anios            = p->anios;
            prof.materias_suplente = p->materias_suplente;
        }

        for (const MateriaAsignadaDTO& m : d.materias)
        {
            const int idx = indiceMateria(datos.materias, m.id);
            if (idx < 0)
                continue;
            if (m.plan.isEmpty())
                prof.materias_asignadas.append(idx);
            else
                prof.materias_asignadas_plan.append(AsignacionMateria{idx, m.plan});
        }

        // Si el preset no trae suplentes, se usan los guardados en la ficha.
        if (prof.materias_suplente.isEmpty())
        {
            QSet<QString> agregadas;
            for (const MateriaAsignadaDTO& m : d.materiasSuplentes)
            {
                const int idx = indiceMateria(datos.materias, m.id);
                const QString clave = QStringLiteral("%1|%2").arg(idx).arg(m.plan);
                if (idx >= 0 && !agregadas.contains(clave))
                {
                    agregadas.insert(clave);
                    prof.materias_suplente.append(MateriaSuplente{idx, 1, m.plan});
                }
            }
        }

        for (const DisponibilidadDTO& disp : d.disponibilidad)
        {
            Disponibilidad sol;
            sol.dia  = disp.franja.dia - 1;   // dominio: 0=domingo; solver: 0=lunes
            // Rejilla COMPARTIDA con las preferencias (`proyeccion_preferencias`): cada bloque
            // que cae entero dentro de la franja, en todos los turnos del día.
            sol.slot = slotsDeFranja(disp.franja, turnosOrdenados,
                                     salida.franja_horaria.duracion_minutos);
            if (sol.dia >= 0)
                prof.disponibilidad.append(sol);
        }

        salida.profesores.append(prof);
    }

    // Planes EMBEBIDOS (RF-13): los referenciados por los cursos de la generación **más los
    // que usan los docentes**. Criterio determinista: primero los de los cursos en su orden y
    // después los de los docentes en el suyo; sin duplicados. Un docente sin plan (vacío =
    // cualquiera, D11) no añade nada; un plan inexistente no se embebe y el filtro D7 del
    // docente lo juzga en V13.
    const auto embeberPlan = [&datos, &salida](const QString& codigo) {
        if (codigo.isEmpty())
            return;
        for (const PlanSolverConfig& p : salida.planes)
            if (p.codigo == codigo)
                return;

        const PlanEstudio* plan = planPorCodigo(datos.planes, codigo);
        if (!plan)
            return;

        PlanSolverConfig embebido;
        embebido.codigo = plan->codigo;
        for (const MateriaEnPlan& m : plan->materias)
        {
            const int idx = indiceMateriaPorNombre(datos.materias, m.materia.nombre);
            if (idx >= 0)
                embebido.materias.append(PlanMateriaConfig{idx, m.curso, m.horas});
        }
        salida.planes.append(embebido);
    };

    for (const CursoSolverConfig& c : salida.cursos)
        embeberPlan(c.plan);
    for (const ProfesorSolverConfig& p : salida.profesores) {
        embeberPlan(p.plan);
        for (const AsignacionMateria& a : p.materias_asignadas_plan)
            embeberPlan(a.plan);
        for (const MateriaSuplente& s : p.materias_suplente)
            embeberPlan(s.plan);
    }

    // Dimensiones derivadas (conteos) + días/slots desde el preset.
    salida.dimensiones.num_profesores = salida.profesores.size();
    salida.dimensiones.num_materias   = salida.materias.size();
    salida.dimensiones.num_aulas      = salida.aulas.size();
    salida.dimensiones.num_cursos     = salida.cursos.size();
    salida.dimensiones.num_dias       = parametros.dimensiones.num_dias;

    int totalSlots = 0;
    for (const TurnoProyectado& t : turnosOrdenados)
        totalSlots += t.numSlots;
    salida.dimensiones.num_slots_dia =
        parametros.dimensiones.num_slots_dia > 0 ? parametros.dimensiones.num_slots_dia
                                                 : totalSlots;

    // Preferencias (013, RF-2/RF-3): SIEMPRE desde los datos, ya proyectadas. La sección del
    // preset no se copia (la salida se construye campo a campo): se ignora y se sobrescribe.
    // Se proyecta sobre la configuración ya completa —cursos, planes, turnos y disponibilidad—
    // y con 0 intervinientes el arreglo queda vacío, así que `toJson` omite la sección.
    const ProyeccionPreferencias proyeccion =
        proyectarPreferencias(datos, salida, duracionMinutos);
    for (const PreferenciaProyectada& interviniente : proyeccion.intervinientes)
    {
        PreferenciaSolverConfig preferencia;
        preferencia.docente = interviniente.docente;
        preferencia.dia     = interviniente.dia;
        preferencia.slot    = interviniente.slot;
        preferencia.sentido = textoDeSentido(interviniente.sentido);
        salida.preferencias.append(preferencia);
    }

    // JSON final: las secciones del contrato 2.0 (sin `preferencias` vacía) + `meta`.
    QJsonObject json = salida.toJson();

    QJsonObject meta;
    meta["descripcion"] = QStringLiteral("Entrada del solver generada por el cliente");
    meta["fecha_modificacion"] =
        ahora.isValid() ? ahora.toString(Qt::ISODate) : QString();
    json["meta"] = meta;

    EntradaConstruida entrada;
    entrada.json          = json;
    entrada.intervinientes = proyeccion.intervinientes;
    entrada.noAplicadas    = proyeccion.noAplicadas;
    return Resultado<EntradaConstruida>::exito(entrada);
}

Resultado<QJsonObject> construirJsonEntrada(const DatosDominio& datos,
                                            const SolverConfig& parametros,
                                            int duracionMinutos,
                                            const QDateTime& ahora)
{
    const Resultado<EntradaConstruida> construida =
        construirEntradaCompleta(datos, parametros, duracionMinutos, ahora);
    if (!construida.ok)
        return Resultado<QJsonObject>::error(construida.mensajeError, construida.codigoError);
    return Resultado<QJsonObject>::exito(construida.valor.json);
}

Resultado<QJsonObject> ConstructorEntradaSolver::construir(const DatosDominio& datos,
                                                           const SolverConfig& parametros,
                                                           int duracionMinutos,
                                                           const QDateTime& ahora)
{
    return construirJsonEntrada(datos, parametros, duracionMinutos, ahora);
}
