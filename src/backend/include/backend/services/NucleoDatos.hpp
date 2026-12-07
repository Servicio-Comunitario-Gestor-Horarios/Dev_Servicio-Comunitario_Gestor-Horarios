#pragma once

/**
 * @file NucleoDatos.hpp
 * @brief Fachada única de acceso a los dominios de datos del cliente (RF-2).
 *
 * Envuelve los servicios de dominio sobre una misma conexión `QSqlDatabase` y
 * expone el CRUD que consume la interfaz (docentes, aulas, materias, planes de
 * estudio, cursos y turnos con sus eventos, y el catálogo de tipos de aula). No
 * reimplementa la lógica de los servicios: los delega.
 */

#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QVector>

#include "backend/resultado.hpp"
#include "backend/database/comprobacion_validez.hpp"
#include "backend/services/GestorPendientes.hpp"
#include "backend/services/ServicioAula.hpp"
#include "backend/services/ServicioCapacidadHoraria.hpp"
#include "backend/services/ServicioCargaHoraria.hpp"
#include "backend/services/ServicioComposicionPlan.hpp"
#include "backend/services/ServicioConfiguracionHoraria.hpp"
#include "backend/services/ServicioPreferencias.hpp"
#include "backend/services/ServicioCursos.hpp"
#include "backend/services/ServicioMaterias.hpp"
#include "backend/services/ServicioPlanesEstudio.hpp"
#include "backend/services/ServicioProfesor.hpp"
#include "backend/services/ServicioTiposAula.hpp"
#include "backend/services/ServicioTurnosEventos.hpp"
#include "backend/services/cascada.hpp"

/// Resultado de repartir aulas fijas entre los cursos que aún no tienen una.
struct ResumenAulasFijas {
    int asignadas = 0;              ///< Cursos que recibieron un aula en esta pasada.
    QStringList cursosSinTurno;     ///< No se pueden asignar sin turno declarado.
    QStringList cursosSinAula;      ///< No quedan aulas generales libres en su turno.
};

class NucleoDatos {
public:
    explicit NucleoDatos(QSqlDatabase& db);

    // ─── Docentes ─────────────────────────────────────────────────────────

    Resultado<QVector<ProfesorDTO>> listarDocentes() const;
    Resultado<ProfesorDTO> obtenerDocente(const QString& id) const;
    Resultado<ProfesorDTO> crearDocente(const QString& id, const QString& nombre,
                                        const QString& email,
                                        const QString& telefono = QString());
    Resultado<ProfesorDTO> actualizarDocente(const QString& id, const QString& nombre,
                                             const QString& email,
                                             const QString& telefono = QString());
    bool eliminarDocente(const QString& id);

    // NUEVO: Manejo de materias asignadas a un docente
    bool asignarMateriaPorNombre(const QString& idProfesor, const QString& nombreMateria,
                                 const QString& plan);
    bool limpiarMaterias(const QString& idProfesor);

    /**
     * @brief Guarda de forma atómica la ficha completa de un docente.
     *
     * Reemplaza disponibilidad, preferencias, materias titulares y materias
     * suplentes. Si cualquier parte falla, no se aplica nada. Es la operación
     * que usa el panel de docentes para los botones Guardar/Descartar.
     */
    bool guardarFichaDocente(const QString& idProfesor,
                             const QVector<FranjaHoraria>& disponibilidad,
                             const QVector<PreferenciaDTO>& preferencias,
                             const QVector<MateriaAsignadaDTO>& materiasTitulares,
                             const QVector<MateriaAsignadaDTO>& materiasSuplentes,
                             QString* error = nullptr);

    // ─── Aulas ────────────────────────────────────────────────────────────

    Resultado<QVector<AulaDTO>> listarAulas() const;
    Resultado<AulaDTO> crearAula(const QString& nombre, int capacidad,
                                 const QString& edificio, const QString& piso,
                                 int idTipoAula);
    Resultado<AulaDTO> actualizarAula(int id, const QString& nombre, int capacidad,
                                      const QString& edificio, const QString& piso,
                                      int idTipoAula);
    bool eliminarAula(int id);

    // ─── Materias ─────────────────────────────────────────────────────────

    Resultado<QVector<MateriaDTO>> listarMaterias() const;
    Resultado<MateriaDTO> crearMateria(const QString& nombre,
                                       const QString& requisitos,
                                       int idTipoAula);
    Resultado<MateriaDTO> actualizarMateria(int id, const QString& nombre,
                                            const QString& requisitos,
                                            int idTipoAula);
    bool eliminarMateria(int id);

    // ─── Tipos de aula ────────────────────────────────────────────────────

    Resultado<QVector<TipoAulaDTO>> listarTiposAula() const;
    Resultado<TipoAulaDTO> obtenerTipoAula(int id) const;
    Resultado<TipoAulaDTO> crearTipoAula(const QString& nombre);
    Resultado<TipoAulaDTO> renombrarTipoAula(int id, const QString& nombre);
    /// Error con los dependientes si el tipo está en uso (RF-5).
    Resultado<bool> eliminarTipoAula(int id);

    // ─── Planes de estudio ────────────────────────────────────────────────

    Resultado<QVector<PlanDTO>> listarPlanes() const;
    Resultado<PlanDTO> crearPlan(const QString& codigo, const QString& nombre,
                                 const QString& descripcion = QString());
    Resultado<PlanDTO> actualizarPlan(const QString& codigo, const QString& nombre,
                                      const QString& descripcion = QString());
    Resultado<PlanDTO> obtenerPlan(const QString& codigo) const;

    /// Alta atómica de un plan con sus materias, años y horas semanales.
    Resultado<PlanDTO> crearPlanCompleto(const QString& codigo, const QString& nombre,
                                         const QString& descripcion,
                                         const QVector<PlanMateriaDTO>& materias);

    /// Edición atómica del plan y reemplazo de sus materias (el código no cambia).
    Resultado<PlanDTO> actualizarPlanCompleto(const QString& codigo, const QString& nombre,
                                              const QString& descripcion,
                                              const QVector<PlanMateriaDTO>& materias);

    bool eliminarPlan(const QString& codigo);

    /// Carga horaria (materias con sus horas y año) de un plan de estudio.
    ///
    /// La interfaz de generación la usa para derivar las materias de cada curso
    /// de la entrada del solver (RF-1). Devuelve error si el código está vacío;
    /// un plan sin materias devuelve un vector vacío (no es error).
    Resultado<QVector<CargaHorariaDTO>> listarCargaDePlan(const QString& codigoPlan) const;

    /// Compone un plan de estudio completo —materias con su año y horas— tal y
    /// como lo espera el solver. La interfaz de generación la usa para embeber
    /// (en la entrada) los planes referenciados por los cursos (RF-1).
    /// Devuelve error si el plan no existe o no tiene materias.
    Resultado<PlanEstudio> componerPlanCompleto(const QString& codigoPlan) const;

    // ─── Capacidad horaria (horas disponibles frente a necesarias) ────────

    /// Detalle de horas por plan, año y materia de todos los planes.
    Resultado<QVector<HorasPlanAnioMateriaDTO>> horasPorPlanAnioMateria() const;

    /**
     * @brief Resume las horas disponibles (docentes) y necesarias (planes de los cursos).
     *
     * La base no persiste las horas de aula por docente ni el plan de cada curso: los aporta
     * el frontend. `horasAulaPorDocente` va por **nombre** de docente y `planPorCurso` por
     * **nombre** de curso (`nombreCurso(anio, seccion)`). Sin mapa de horas se usan 36 horas
     * por docente; sin mapa de planes no se calculan las horas necesarias. Ambos casos y las
     * entradas ignoradas se informan en `avisos`, no como error.
     */
    Resultado<ResumenCapacidadHorariaDTO> resumenCapacidadHoraria(
        const QMap<QString, int>& horasAulaPorDocente = {},
        const QMap<QString, QString>& planPorCurso = {}) const;

    // ─── Cursos ───────────────────────────────────────────────────────────

    Resultado<QVector<CursoDTO>> listarCursos() const;
    Resultado<CursoDTO> crearCurso(int anio, const QString& seccion,
                                   const QString& turno = QString(), int aula = -1);
    Resultado<CursoDTO> actualizarCurso(int id, int anio, const QString& seccion,
                                        const QString& turno = QString(), int aula = -1);
    bool eliminarCurso(int id);

    /// Reparte aulas del tipo general entre los cursos sin aula fija, sin repetir
    /// aula dentro de un mismo turno. Los cursos sin turno se informan y no se tocan.
    Resultado<ResumenAulasFijas> asignarAulasFijasPendientes();

    // ─── Turnos y eventos ─────────────────────────────────────────────────

    Resultado<QVector<TurnoDTO>> listarTurnos() const;
    Resultado<TurnoDTO> obtenerTurno(const QString& nombre) const;
    Resultado<TurnoDTO> crearTurno(const QString& nombre, const QTime& inicio,
                                   const QTime& fin, int numSlots);
    /// Si se reducen franjas, sin `eliminarEventosFueraDeRango` devuelve el
    /// error con los eventos afectados (RF-4).
    Resultado<TurnoDTO> actualizarTurno(const QString& nombre, const QTime& inicio,
                                        const QTime& fin, int numSlots,
                                        bool eliminarEventosFueraDeRango = false);
    bool eliminarTurno(const QString& nombre);
    /// Guardado conjunto y atómico de turnos y eventos (Configuración → Turnos).
    Resultado<QVector<TurnoDTO>> guardarTurnos(const QVector<TurnoDTO>& turnos);

    /// Alta de un evento; `orden == 0` pide el automático (máximo + 1).
    Resultado<EventoDTO> agregarEvento(const QString& turno, const QString& nombre,
                                       int despuesDeSlot, int duracion,
                                       const QTime& inicio = QTime(),
                                       const QTime& fin = QTime(), int orden = 0);
    /// Edición por identidad; el turno del evento no cambia.
    Resultado<EventoDTO> actualizarEvento(int id, const QString& nombre, int despuesDeSlot,
                                          int duracion, const QTime& inicio, const QTime& fin,
                                          int orden);
    bool eliminarEvento(int id);
    /// Eventos que quedarían fuera si el turno se redujera a `numSlots` (RF-4).
    Resultado<QVector<EventoDTO>> eventosFueraDeRango(const QString& turno,
                                                      int numSlots) const;

    // ─── Configuración global de la hora académica (RF-1, RF-2) ───────────

    /// Valor efectivo de la duración y si proviene del defecto (35 sin fila).
    Resultado<ConfiguracionHoraria> configuracionHoraria() const;
    /// Valida 30–90 y guarda la configuración; inválida no cambia el anterior.
    Resultado<ConfiguracionHoraria> guardarConfiguracionHoraria(int duracionMinutos);

    // ─── Preferencias horarias del docente (RF-3) ─────────────────────────

    /// Alta de una preferencia; si falla queda pendiente y se puede reintentar.
    Resultado<PreferenciaDTO> agregarPreferencia(const QString& idProfesor,
                                                 const FranjaHoraria& franja,
                                                 SentidoPreferencia sentido);
    /// Preferencias del docente por día, inicio, fin e id; vacío no es error.
    Resultado<QVector<PreferenciaDTO>> listarPreferencias(const QString& idProfesor) const;
    /// Edición por identidad; si falla queda pendiente y se puede reintentar.
    Resultado<PreferenciaDTO> actualizarPreferencia(int id, const FranjaHoraria& franja,
                                                    SentidoPreferencia sentido);
    /// Baja por identidad; distingue «no existe».
    Resultado<bool> eliminarPreferencia(int id);
    /// Borra solo las preferencias del docente y devuelve cuántas borró.
    Resultado<int> limpiarPreferencias(const QString& idProfesor);

    // ─── Eliminación en cascada (RF-2) ────────────────────────────────────

    /**
     * @brief Lista los registros que se eliminarían en cascada.
     *
     * El frontend la usa para mostrar los dependientes y pedir confirmación
     * explícita antes de continuar. No modifica ningún dato.
     */
    QVector<Dependencia> dependientesDe(const QString& dominio, const QString& id) const;

    /**
     * @brief Elimina `dominio`/`id` y sus dependientes de forma atómica.
     *
     * Todo ocurre en una sola transacción: si cualquier borrado falla, se
     * revierte y no queda ninguna parte aplicada (RF-2).
     */
    bool eliminarConCascada(const QString& dominio, const QString& id);

    // ─── Cambios pendientes y reintento (RF-3, RNF-3, RNF-4) ──────────────

    /// Gestor de cambios pendientes: estado por registro y guardia de cierre.
    GestorPendientes& gestorPendientes();
    const GestorPendientes& gestorPendientes() const;

    /// Indica si hay cambios pendientes de reintento (guardia de cierre, RF-6).
    bool hayPendientes() const;

    /**
     * @brief Reintenta el cambio pendiente `id`.
     *
     * Si tiene éxito, deja de estar pendiente; si vuelve a fallar, se conserva.
     */
    Resultado<bool> reintentarPendiente(qint64 id);

    // ─── Validez de la base (016 RF-1) ────────────────────────────────────

    /// Comprobación única de validez de la base. Solo lectura; mismo predicado que la
    /// apertura y que los otros dos momentos. Coste de metadatos, sin datos de dominio.
    validez_base::Comprobacion comprobarValidezBase() const;

private:
    QSqlDatabase& m_db;

    /// Consulta recursiva de los dependientes de `dominio`/`id`.
    QVector<Dependencia> recolectarDependientes(const QString& dominio,
                                                const QString& id) const;

    /// Borra `dominio`/`id` y sus dependientes dentro de la transacción activa.
    bool borrarRecursivo(const QString& dominio, const QString& id);

    ServicioProfesor m_profesor;
    ServicioAula m_aula;
    ServicioMaterias m_materias;
    ServicioTiposAula m_tipos;
    ServicioPlanesEstudio m_planes;
    ServicioCargaHoraria m_carga;
    ServicioCapacidadHoraria m_capacidad;
    ServicioComposicionPlan m_composicion;
    ServicioCursos m_cursos;
    ServicioTurnosEventos m_turnos;
    ServicioConfiguracionHoraria m_configuracion;
    ServicioPreferencias m_preferencias;

    /// Estado en memoria de las escrituras fallidas pendientes de reintento.
    GestorPendientes m_pendientes;
};
