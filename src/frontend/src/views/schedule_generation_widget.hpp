#pragma once

/**
 * @file schedule_generation_widget.hpp
 * @brief Vista de «Generación de horario»: configuración inicial, disparo de la
 *        generación y persistencia del resultado (RF-1).
 *
 * Presenta todos los parámetros que el motor necesita —franja horaria,
 * dimensiones, plan/turno/nº de estudiantes por curso, y horas/turno/plan/años
 * y materias suplentes por docente— más la opción global de aulas fijas. Las
 * materias y sus horas por curso se derivan del plan de estudio elegido; los
 * slots de cada turno ya vienen definidos por los turnos de la base, así que no
 * se configuran aquí. Al generar, compone la entrada del solver, la envía por
 * IPC y, si hay solución, guarda el horario en la carpeta de horarios y avisa
 * por `horarioGenerado`.
 *
 * Cuerpo condicionado a `GESTOR_TIENE_BACKEND`: sin backend la vista muestra un
 * mensaje informativo.
 */

#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "services/generacion_tipos.hpp"

#include "backend/services/ServicioCursos.hpp"
#include "backend/services/proyeccion_preferencias.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;

class NucleoDatos;
class InternalClient;

class ServicioGeneracion;
class PuertoSolverIpc;

class ScheduleGenerationWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ScheduleGenerationWidget(QWidget* parent = nullptr);
    ~ScheduleGenerationWidget() override;

    /// Inyecta el núcleo de datos del cliente (no se posee).
    void setNucleoDatos(NucleoDatos* nucleo);
    /// Inyecta el cliente IPC (no se posee).
    void setClient(InternalClient* client);
    /// Directorio donde se guardan los horarios generados.
    void setSchedulesDirectory(const QString& directorio);

    /// Vuelve a leer cursos/docentes/planes del núcleo y repuebla las tablas.
    void recargarDesdeNucleo();

    /**
     * @brief Refresca cursos y catálogos sin perder lo elegido en docentes.
     *
     * Se usa tras crear o eliminar años/secciones: actualiza la tabla de cursos
     * y las opciones de años de los docentes, conservando las horas, el turno y
     * el plan que el usuario ya hubiera ajustado.
     */
    void refrescarCursos();

    /// Relee días/aula fija de la configuración (ventana de Configuración → Avanzado)
    /// sin tocar las tablas de cursos y docentes.
    void recargarConfiguracionAvanzada();

    /**
     * @brief Refresca la tabla de docentes si la base ganó o perdió docentes.
     *
     * Conserva los valores ya elegidos para los docentes que siguen; los nuevos
     * entran con sus preferencias (o los valores por defecto). Se llama al abrir
     * la vista, para no exigir reiniciar la aplicación tras un alta.
     */
    void sincronizarDocentes();

    /// Reaplica los colores del tema (claro/oscuro) en caliente.
    void actualizarTema(bool modoOscuro);

signals:
    /// Se generó y guardó un horario. `datosVisualizacion` es el JSON en el
    /// formato de la sección de visualización; `rutaArchivo` la ubicación.
    void horarioGenerado(const QJsonObject& datosVisualizacion, const QString& rutaArchivo);

private slots:
    void onGenerarClicked();
    void onGeneracionFinalizada();
    void onCargarPreset();
    void onGuardarPreset();

private:
    void construirUi();
    void aplicarEstilo();
    void poblarPlanes();
    void poblarCursos();
    void poblarDocentes();

    /// Guarda turno y aula fija de la fila de curso indicada.
    void guardarCursoDeFila(int fila);
    /// Refresca solo las aulas de los cursos tras una autoasignación.
    void sincronizarAulasDesdeNucleo();
    /// Muestra cuántos cursos siguen sin aula fija.
    void actualizarEstadoAulasFijas();
    /// Reparte aulas generales libres. Devuelve false si queda algún curso sin aula.
    bool completarAulasFijas(bool silencioso);
    /// Reúne los años de los cursos y las materias existentes (para los selectores).
    void poblarCatalogos();

    /// Relee los ajustes avanzados y refresca el resumen visible.
    void actualizarResumenParametros();

    /// Rellena con las preferencias del formulario las filas de docente que el
    /// usuario no haya ajustado a mano (ni vengan de un preset cargado).
    void aplicarPreferenciasDocentes();

    GeneracionSolver::OpcionesUI leerOpciones() const;
    void aplicarOpciones(const GeneracionSolver::OpcionesUI& opciones);

    bool validarConfiguracion(const GeneracionSolver::OpcionesUI& opciones,
                              QString& error) const;

    QString guardarHorario(const QJsonObject& datos) const;
    void establecerEstado(const QString& texto, bool error = false);

    NucleoDatos* m_nucleo = nullptr;
    InternalClient* m_client = nullptr;
    QString m_schedulesDir;

    // ── Controles ─────────────────────────────────────────────────────────
    QLabel* m_lblParametros = nullptr;
    QTableWidget* m_tablaCursos = nullptr;
    QTableWidget* m_tablaDocentes = nullptr;
    QPushButton* m_btnGenerar = nullptr;
    QPushButton* m_btnCargarPreset = nullptr;
    QPushButton* m_btnGuardarPreset = nullptr;
    QPushButton* m_btnSugerirHoras = nullptr;
    QLabel* m_lblAulasFijas = nullptr;
    QLabel* m_lblEstado = nullptr;
    QProgressBar* m_progreso = nullptr;

    // Parámetros que vienen de Configuración → Avanzado (QSettings y núcleo).
    int  m_numDias = 5;
    bool m_usarAulasFijas = true;
    int  m_slotsDia = 0;          ///< Suma de las franjas de los turnos de la base.

    // ── Estado de generación ──────────────────────────────────────────────
    ServicioGeneracion* m_servicio = nullptr;
    PuertoSolverIpc* m_puerto = nullptr;
    GeneracionSolver::ContextoHorario m_contexto;
    QJsonObject m_entradaActual;
    /// Preferencias que no intervinieron en la última composición (013, RF-8): viajan al
    /// servicio para informar el cumplimiento del resultado.
    QVector<PreferenciaNoAplicada> m_preferenciasNoAplicadas;

    // ── Datos auxiliares (por fila) ───────────────────────────────────────
    QStringList m_planesCodigos;
    QStringList m_turnosNombres;
    QStringList m_cursosNombres;
    QVector<int> m_cursosIds;              ///< Id de cada fila de la tabla de cursos.
    QVector<CursoDTO> m_cursosDatos;       ///< Curso de cada fila (identidad persistida).
    QStringList m_docentesNombres;
    QStringList m_docentesIds;         ///< Id de cada fila de la tabla de docentes.
    QSet<QString> m_docentesAjustados; ///< Filas con valores propios (manuales o de un preset).
    QVector<int> m_aniosDisponibles;   ///< Años de los cursos de la base.
    QStringList m_materiasDisponibles; ///< Materias existentes (para suplencias).
    bool m_defaultsApplied = false; ///< Los valores por defecto se derivan una vez.
    bool m_estadoError = false;     ///< El último estado mostrado es un error.
};
