/**
 * @file teacher_list_widget.hpp
 * @brief Listado de docentes con panel de disponibilidad, preferencias y materias.
 *
 * El panel derecho implementa las issues #94 y #95: pestañas reales, rejilla
 * construida con los turnos/recesos y la duración de franja de la base, y
 * gestión de materias titulares/suplentes. Todo se guarda en la base de datos
 * mediante `NucleoDatos::guardarFichaDocente`.
 */

#pragma once

#include <QWidget>
#include <QTableWidget>
#include <QPushButton>
#include <QLabel>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTime>
#include <QVector>

#include "backend/data/franja_horaria.hpp"
#include "backend/services/ServicioPreferencias.hpp"
#include "backend/services/ServicioProfesor.hpp"
#include "services/rejilla_docente.hpp"

class NucleoDatos;
class InternalClient;
class QTabWidget;
class QListWidget;
class QLineEdit;
class QComboBox;

class TeacherListWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TeacherListWidget(QWidget *parent = nullptr);
    ~TeacherListWidget() override = default;

    void setNucleoDatos(NucleoDatos* nucleo);
    void setClient(InternalClient* client);
    void actualizarTema(bool modoOscuro);

    /// Reconstruye la rejilla con la configuración vigente (días, turnos y
    /// duración) y recarga el docente seleccionado. Si hay cambios sin guardar,
    /// pide confirmación antes de descartarlos.
    void recargarConfiguracion();

public slots:
    void cargarDocentes();

private slots:
    void abrirFormularioNuevo();
    void abrirFormularioEditar(int fila);
    void eliminarDocente(int fila);
    void onDocenteSeleccionado();

    void onDisponibilidadCellClicked(int fila, int columna);
    void onPreferenciasCellClicked(int fila, int columna);
    void gestionarTitulares();
    void gestionarSuplentes();
    void guardarCambios();
    void descartarCambios();

private:
    /// Una fila de las rejillas: una hora académica o un evento/receso.
    using FilaRejilla = RejillaDocente::Fila;

    void setupUi();
    void construirRejillas();
    void repintarRejillas();
    void repintarAsignaturas();
    void actualizarEstadoCambios();
    void actualizarTitulosPestanas();

    void cargarDocenteActual();
    void limpiarPanelDocente();
    void seleccionarFilaPorCedula(const QString& cedula);
    bool pedirConfirmacionCambios();

    /// Reconstruye los filtros de turno y plan conservando el valor elegido.
    void actualizarFiltrosDocentes();
    /// Oculta las filas que no coinciden con la búsqueda o los filtros.
    void filtrarDocentes();

    bool tieneCambios() const;
    bool celdaDisponible(int fila, int columna) const;

    NucleoDatos* m_nucleo = nullptr;
    InternalClient* m_client = nullptr;

    // Columna izquierda
    QTableWidget* m_table = nullptr;
    QPushButton* m_registerButton = nullptr;
    QLineEdit* m_buscar = nullptr;
    QComboBox* m_filtroTurno = nullptr;
    QComboBox* m_filtroPlan = nullptr;
    QLabel* m_contadorDocentes = nullptr;

    // Columna derecha
    QLabel* m_detalleNombre = nullptr;
    QTabWidget* m_tabs = nullptr;
    QTableWidget* m_gridDisponibilidad = nullptr;
    QTableWidget* m_gridPreferencias = nullptr;
    QListWidget* m_listTitulares = nullptr;
    QListWidget* m_listSuplentes = nullptr;
    QPushButton* m_btnGestionarTitulares = nullptr;
    QPushButton* m_btnGestionarSuplentes = nullptr;
    QLabel* m_avisoMaterias = nullptr;
    QLabel* m_estadoGuardado = nullptr;
    QWidget* m_panelGuardado = nullptr;
    QPushButton* m_btnGuardar = nullptr;
    QPushButton* m_btnDescartar = nullptr;

    // Estado de la ficha seleccionada
    QVector<FilaRejilla> m_filas;
    QString m_cedulaActual;
    int m_filaActual = -1;
    int m_numDias = 5;
    bool m_gridConstruida = false;
    bool m_isDark = false;

    /// Franjas y preferencias tal como estaban al abrir la ficha. Se conservan
    /// al guardar para no borrar los días que la rejilla no muestra.
    QVector<FranjaHoraria> m_disponibilidadOriginal;
    QVector<PreferenciaDTO> m_preferenciasOriginal;

    QSet<int> m_noDisponible;
    QSet<int> m_noDisponibleOriginal;
    QSet<int> m_preferidas;
    QSet<int> m_preferidasOriginal;
    QSet<int> m_evitadas;
    QSet<int> m_evitadasOriginal;

    QStringList m_titulares;
    QStringList m_titularesOriginal;
    QStringList m_suplentes;
    QStringList m_suplentesOriginal;
    /// Etiqueta visible de una materia ("Nombre — plan" o "Nombre") -> asignación.
    QHash<QString, MateriaAsignadaDTO> m_opcionesMaterias;
};
