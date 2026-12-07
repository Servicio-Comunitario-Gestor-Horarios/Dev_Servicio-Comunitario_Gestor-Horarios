#include "backend/solver/config/contrato_solver.hpp"
#include "backend/solver/config/solver_config.hpp"

#include "common/aforo_aula.hpp"
#include "common/tipo_general.hpp"

namespace {
    int bloquesConDuracion(int horas, int duracion_minutos) {
        // Rectificación (2026-10-17, constitución §7): la hora académica es un bloque, no una
        // hora de reloj. La conversión es la IDENTIDAD: bloques(horas) = horas, sin multiplicar
        // por 60 ni dividir por `duracion_minutos`. `duracion_minutos` define solo la duración
        // real de la franja (rejilla horaria, receso y disponibilidad) y NO interviene en la
        // conversión. Se conserva en la firma por estabilidad de los call sites y como guarda
        // defensiva: `0` si `duracion_minutos <= 0` (V2 ya rechaza ese caso antes de resolver).
        if (duracion_minutos <= 0) {
            return 0;
        }
        return horas;
    }
}

int bloques(int horas, int duracion_minutos) {
    return bloquesConDuracion(horas, duracion_minutos);
}

int bloquesAula(int horas_aula, int duracion_minutos) {
    return bloquesConDuracion(horas_aula, duracion_minutos);
}

QString claveCurso(int anio, const QString& seccion) {
    return QStringLiteral("%1|%2").arg(anio).arg(seccion);
}

QString claveTipo(const QString& nombre) {
    // Envoltorio conservado por compatibilidad de firma: el algoritmo es único y
    // vive en `common/tipo_general.hpp`.
    return tipo_general::claveNormalizada(nombre);
}

QString tipoGeneralAula() {
    // Convención fija por nombre (decisión del 2026-10-26): no hay columna, sección de
    // contrato ni consulta a la base. El literal vive en la definición única.
    return tipo_general::nombre();
}

QVector<PlanMateriaConfig> materiasDelCurso(const SolverConfig &config, const CursoSolverConfig &curso){
    for (const PlanSolverConfig& plan : config.planes) {
        if (plan.codigo != curso.plan) {
            continue;
        }

        QVector<PlanMateriaConfig> materias;
        for (const PlanMateriaConfig& m : plan.materias) {
            if (m.curso == curso.anio) {
                materias.append(m);
            }
        }
        return materias;
    }
    return {};
}

QVector<int> slotsTurno(const SolverConfig& config, const QString& turno) {
    for (const TurnoConfig& t : config.turnos.turnos)
        if (t.nombre == turno)
            return t.slot;
    return {};
}

QSet<FranjaSemana> franjasDelCurso(const SolverConfig& config, const CursoSolverConfig& curso) {
    QSet<FranjaSemana> franjas;
    const QVector<int> slotsDelCurso = slotsTurno(config, curso.turno);
    for (int d = 0; d < config.dimensiones.num_dias; ++d)
        for (int s : slotsDelCurso)
            franjas.insert(FranjaSemana{d, s});
    return franjas;
}

int franjasSemanales(const SolverConfig& config, const CursoSolverConfig& curso) {
    return franjasDelCurso(config, curso).size();
}

QSet<FranjaSemana> franjasDelTipo(const SolverConfig& config, const QString& clave) {
    QSet<FranjaSemana> franjas;
    for (const CursoSolverConfig& curso : config.cursos) {
        bool requiereElTipo = false;
        for (const PlanMateriaConfig& mc : materiasDelCurso(config, curso)) {
            if (mc.materiaIDx < 0 || mc.materiaIDx >= config.materias.size()) continue;
            if (claveTipo(config.materias[mc.materiaIDx].tipo) == clave) {
                requiereElTipo = true;
                break;
            }
        }
        if (requiereElTipo) franjas.unite(franjasDelCurso(config, curso));
    }
    return franjas;
}

int demandaDelTipo(const SolverConfig& config, const QString& clave) {
    int total = 0;
    for (const CursoSolverConfig& curso : config.cursos) {
        for (const PlanMateriaConfig& mc : materiasDelCurso(config, curso)) {
            if (mc.materiaIDx < 0 || mc.materiaIDx >= config.materias.size()) continue;
            if (claveTipo(config.materias[mc.materiaIDx].tipo) == clave)
                total += bloques(mc.horasSemanales, config.franja_horaria.duracion_minutos);
        }
    }
    return total;
}

int aulasDelTipo(const SolverConfig& config, const QString& clave) {
    int aulas = 0;
    for (const AulaSolverConfig& aula : config.aulas)
        if (claveTipo(aula.tipo) == clave) ++aulas;
    return aulas;
}

int aforoDelTipo(const QString& clave) {
    return aforo_aula::aforoDeClave(clave);
}

int aforoDelAula(const SolverConfig& config, int indice) {
    // Índice inválido → 1 (RF-7): un aula que no existe no puede tener aforo mayor.
    if (indice < 0 || indice >= config.aulas.size()) return 1;
    return aforoDelTipo(claveTipo(config.aulas[indice].tipo));
}

int posicionesDePar(const TurnoConfig& turno, const QVector<EventoConfig>& eventos) {
    int total = 0;
    for (const QVector<int>& segmento : segmentosTurno(turno, eventos))
        total += segmento.size() / 2;   // ⌊|segmento|/2⌋
    return total;
}

int capacidadDelTipo(const SolverConfig& config, const QString& clave) {
    // RF-6 (018): capacidad = aulas × franjas × aforo del tipo.
    return aulasDelTipo(config, clave) * franjasDelTipo(config, clave).size()
           * aforoDelTipo(clave);
}

namespace
{
    bool planCompatible(const QString& planAsignado, const QString& planCurso)
    {
        return planAsignado.isEmpty() || planAsignado == planCurso;
    }
} // namespace

bool docenteEsTitular(const ProfesorSolverConfig& prof, const QString& planCurso,
                      int materiaIDx) {
    if (prof.materias_asignadas.contains(materiaIDx)) return true;
    for (const AsignacionMateria& a : prof.materias_asignadas_plan)
        if (a.materiaIDx == materiaIDx && planCompatible(a.plan, planCurso))
            return true;
    return false;
}

bool docenteOptaPorMateria(const ProfesorSolverConfig& prof, const QString& planCurso,
                           int materiaIDx) {
    if (docenteEsTitular(prof, planCurso, materiaIDx)) return true;
    for (const MateriaSuplente& s : prof.materias_suplente)
        if (s.materiaIDx == materiaIDx && planCompatible(s.plan, planCurso))
            return true;
    return false;
}

QVector<int> slotsDisponibles(const SolverConfig& config, const CursoSolverConfig& curso,
                              const ProfesorSolverConfig& prof, int dia) {
    QVector<int> disponibles;
    const QVector<int> slotsCurso = slotsTurno(config, curso.turno);            // D11
    const QVector<int> slotsProfesor =
        prof.turno.isEmpty() ? QVector<int>() : slotsTurno(config, prof.turno);

    QVector<int> dispDia;
    // Un docente puede declarar varios rangos el mismo día (por ejemplo, antes y después del
    // receso). Se unen todos: quedarse con el primero recortaba su disponibilidad real.
    for (const Disponibilidad& disp : prof.disponibilidad)
        if (disp.dia == dia)
            dispDia += disp.slot;

    for (int s : slotsCurso) {
        if (!dispDia.contains(s)) continue;                                     // disponibilidad
        if (!prof.turno.isEmpty() && !slotsProfesor.contains(s)) continue;      // D6
        disponibles.append(s);
    }
    return disponibles;
}

bool docenteCandidatoElegible(const SolverConfig& config, const CursoSolverConfig& curso,
                              const ProfesorSolverConfig& prof, int materiaIDx) {
    if (!docenteOptaPorMateria(prof, curso.plan, materiaIDx)) return false;     // titular o suplente
    if (!prof.plan.isEmpty() && prof.plan != curso.plan) return false;          // D7
    if (!prof.anios.isEmpty() && !prof.anios.contains(curso.anio)) return false; // D13
    for (int d = 0; d < config.dimensiones.num_dias; ++d)
        if (!slotsDisponibles(config, curso, prof, d).isEmpty()) return true;
    return false;
}

QVector<QVector<int>> segmentosTurno(const TurnoConfig& turno, const QVector<EventoConfig>& eventos)
{
    // 1. Obtener eventos de este turno
    QVector<EventoConfig> eventosTurno;
    for (const EventoConfig& e : eventos)
        if (e.turno == turno.nombre)
            eventosTurno.append(e);

    // 2. Ordenar eventos por despues_de_slot (y orden dentro de la posición)
    std::sort(eventosTurno.begin(), eventosTurno.end(),
              [](const EventoConfig& a, const EventoConfig& b) {
                  if (a.despues_de_slot != b.despues_de_slot)
                      return a.despues_de_slot < b.despues_de_slot;
                  return a.orden < b.orden;
              });

    // 3. Cortar slots por eventos
    // `despues_de_slot` es 1-based y RELATIVO al turno: 2 significa "tras la
    // segunda franja del turno". La posición 0 ("antes de la primera franja") no
    // corta ningún segmento: se convierte a índice -1 y se ignora, porque el acto
    // de entrada no separa clases consecutivas.
    if (turno.slot.isEmpty()) {
        return {};
    }

    QVector<QVector<int>> segmentos;
    int inicioRel = 0;  // índice relativo dentro de turno.slot
    for (const EventoConfig& e : eventosTurno) {
        int corteRel = e.despues_de_slot - 1;   // 1-based → 0-based
        if (corteRel >= 0 && corteRel < turno.slot.size() && inicioRel <= corteRel) {
            QVector<int> seg;
            for (int i = inicioRel; i <= corteRel; ++i)
                seg.append(turno.slot[i]);
            if (!seg.isEmpty()) segmentos.append(seg);
            inicioRel = corteRel + 1;
        }
    }
    // Último segmento
    if (inicioRel < turno.slot.size()) {
        QVector<int> seg;
        for (int i = inicioRel; i < turno.slot.size(); ++i)
            seg.append(turno.slot[i]);
        if (!seg.isEmpty()) segmentos.append(seg);
    }
    // Si no hay eventos, devolver todos los slots
    if (segmentos.isEmpty() && !turno.slot.isEmpty()) {
        segmentos.append(turno.slot);
    }
    return segmentos;
}

