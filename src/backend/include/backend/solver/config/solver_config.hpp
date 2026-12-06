#pragma once

/**
 * @file solver_config.hpp
 * @brief Estructuras de configuración del solver CP-SAT (contrato 2.0; specs 005 y 010).
 *
 * El curso se identifica por `anio`+`seccion`; su `plan` (obligatorio) es la fuente de
 * sus materias y horas; los planes van EMBEBIDOS; el modo `aula_fija` es GLOBAL; el
 * docente puede limitarse a unos `anios`. `horas_requeridas` viaja como dato de dominio
 * (el solver no lo usa).
 */

#include <QJsonObject>
#include <QString>
#include <QVector>

#include "backend/resultado.hpp"

/* Auxiliares */
struct MateriaCurso    { int materiaIDx = 0; int horasSemanales = 0; };
struct MateriaSuplente { int materiaIDx = 0; int peso = 0; QString plan; };

/// Asignación titular con ámbito de plan; plan vacío = cualquier plan.
struct AsignacionMateria { int materiaIDx = 0; QString plan; };
struct Disponibilidad  { int dia = 0; QVector<int> slot; };

/// Preferencia horaria del docente ya PROYECTADA sobre la rejilla (spec 013, RF-2).
///
/// Simétrica de `Disponibilidad{dia, slot}`: el docente va por índice (como las aulas y las
/// materias) y el día es el de la GENERACIÓN (0 = lunes … num_dias-1). La configuración no
/// transporta rangos de reloj: la proyección es de la construcción de la entrada.
struct PreferenciaSolverConfig {
    int          docente = -1;  ///< índice en `profesores` (V19)
    int          dia = -1;      ///< día de la GENERACIÓN (0 = lunes … num_dias-1)
    QVector<int> slot;          ///< slots absolutos del día
    QString      sentido;       ///< "preferida" | "evitada"
};

/* Planes embebidos */
struct PlanMateriaConfig { int materiaIDx = 0; int curso = 0; int horasSemanales = 0; };
struct PlanSolverConfig  { QString codigo; QVector<PlanMateriaConfig> materias; };

/* Entidades */
struct CursoSolverConfig {
    int     anio = 0;
    QString seccion;
    QString turno;                 ///< obligatorio para generar (V7)
    int     num_estudiantes = -1;  ///< opcional; -1 = ausente (V9)
    QString plan;                  ///< codigo (obligatorio)
    int     aula = -1;             ///< indice de aula (o -1); se usa con el modo global
};

struct ProfesorSolverConfig {
    QString nombre;
    int horas_requeridas = -1;     ///< opcional: dato de dominio; -1 = ausente;
                                   ///< el solver NO lo usa
    int horas_aula = 0;            ///< tope de horas de aula (obligatorio)
    QString turno;                 ///< "" = cualquiera
    QString plan;                  ///< "" = cualquiera
    QVector<int> anios;            ///< vacio = cualquiera
    QVector<int> materias_asignadas;
    QVector<MateriaSuplente> materias_suplente;
    QVector<Disponibilidad> disponibilidad;
    /// Asignaciones titulares limitadas a un plan (campo al final para no romper las
    /// inicializaciones agregadas existentes; vacío = todas globales).
    QVector<AsignacionMateria> materias_asignadas_plan;
};

struct MateriaSolverConfig {
    QString nombre;
    QString tipo;                  ///< tipo de aula requerido (obligatorio, V16)
};
struct AulaSolverConfig    { QString nombre; QString tipo; int capacidad = 0; };

/* Configuracion */
struct DimensionesConfig   { int num_profesores = 0, num_materias = 0, num_aulas = 0,
                                 num_cursos = 0, num_dias = 0, num_slots_dia = 0; };
struct FranjaHorariaConfig { int duracion_minutos = 0, slots_por_turno = 0; };
struct TurnoConfig {
    QString nombre;
    QVector<int> slot;             ///< slots absolutos del día
    QString inicio;                ///< HH:mm, ventana del turno (V2); vacío = ausente
    QString fin;
};
struct TurnosConfig        { QVector<TurnoConfig> turnos; };

/// Evento del turno: sucede después de una franja y dura un tiempo (contrato 2.0).
///
/// Sin identidad: la identidad del evento no viaja en el contrato. Los eventos se
/// distinguen por `nombre`, `turno`, `despues_de_slot` y `orden`.
struct EventoConfig {
    QString nombre;                ///< No vacío
    QString turno;                 ///< Turno existente
    int despues_de_slot = 0;       ///< Posición dentro del turno (1..slots)
    int orden = 0;                 ///< Orden dentro de la posición (>= 1)
    int duracion = 0;              ///< Duración en minutos (> 0)
    QString inicio;                ///< HH:mm; vacío = ausente
    QString fin;
};

struct SolverConfig {
    QString version = QStringLiteral("2.0");   ///< version de formato producida y aceptada (RF-1)
    bool aula_fija = true;                     ///< modo GLOBAL
    DimensionesConfig dimensiones;
    FranjaHorariaConfig franja_horaria;
    TurnosConfig turnos;
    QVector<EventoConfig> eventos;             ///< eventos del turno (sustituyen a `recesos`)
    QVector<PlanSolverConfig> planes;          ///< embebidos (solo los referenciados)
    QVector<CursoSolverConfig> cursos;
    QVector<ProfesorSolverConfig> profesores;
    /// Sección OPCIONAL `preferencias` (013): ausente = sin preferencias. Ya proyectada.
    QVector<PreferenciaSolverConfig> preferencias;
    QVector<MateriaSolverConfig> materias;
    QVector<AulaSolverConfig> aulas;

    static Resultado<SolverConfig> fromJson(const QJsonObject& obj);
    QJsonObject toJson() const;
};
