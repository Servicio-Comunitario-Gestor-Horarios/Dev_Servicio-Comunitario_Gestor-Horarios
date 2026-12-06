#pragma once

#include <QDialog>
#include <QTabWidget>
#include <QVector>
#include "../include/frontend/toggle_switch.hpp"
#include "backend/services/ServicioTurnosEventos.hpp"

class NucleoDatos;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QTableWidget;
class QLabel;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    bool isDarkMode() const;

    /** Núcleo para leer/guardar la duración global de la hora académica. */
    void setNucleoDatos(NucleoDatos* nucleo);

signals:
    void themeChanged(bool isDark); // Avisa en tiempo real cuando se mueve el switch

private slots:
    void cancelarCambios(); // Para revertir si se le da a "Descartar"

private:
    bool guardarConfiguracionAvanzada();

    /// Ajusta los checkboxes para que los días marcados sean un tramo contiguo
    /// desde el lunes. `indice` es 0 = lunes … 5 = sábado.
    void marcarDiasContiguos(int indice, bool marcado);
    /// Número de días seleccionados (1..6) según los checkboxes.
    int diasSeleccionados() const;

    // ─── Pestaña de turnos (edición en memoria) ───────────────────────────
    QWidget* crearTabTurnos();
    void recargarTablaTurnos();
    void agregarTurno();
    void editarTurno();
    void eliminarTurno();
    bool turnoSeleccionado(int* fila);
    bool guardarTurnosEnNucleo();
    bool turnoTieneCursos(const QString& nombre) const;

    ToggleSwitch *m_darkModeSwitch;
    QSpinBox *m_spinDuracion = nullptr;
    QCheckBox *m_checksDias[6] = {};
    QComboBox *m_comboMaxAnios = nullptr;
    QCheckBox *m_checkAulaFija = nullptr;

    QTableWidget* m_tablaTurnos = nullptr;
    QLabel* m_resumenTurnos = nullptr;
    QVector<TurnoDTO> m_turnos;
    bool m_turnosModificados = false;

    NucleoDatos* m_nucleo = nullptr;
    bool m_temaInicial; // Guarda el estado original
    bool m_updatingFromSettings = false; // Evita bucles al actualizar desde settings
};
