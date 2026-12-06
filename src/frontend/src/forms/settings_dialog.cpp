#include "settings_dialog.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimeEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include <backend/services/NucleoDatos.hpp>
#include <backend/services/calculo_eventos.hpp>

#include "frontend/preferencias_generacion.hpp"

namespace {
const char* kOrganizacion = "LiceoRobertSerra";
const char* kAplicacion = "GestorHorarios";

/// Edición de un evento del turno. No expone el orden: la pestaña de turnos lo
/// asigna automáticamente dentro de cada posición.
class EventoDialog : public QDialog
{
public:
    EventoDialog(const EventoDTO& evento, int numSlots, QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(evento.nombre.isEmpty() ? QStringLiteral("Nuevo evento")
                                               : QStringLiteral("Editar evento"));
        setMinimumWidth(360);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();

        m_nombre = new QLineEdit(evento.nombre, this);
        m_posicion = new QSpinBox(this);
        m_posicion->setRange(1, qMax(1, numSlots));
        m_posicion->setValue(evento.despuesDeSlot > 0 ? evento.despuesDeSlot : 1);

        m_duracion = new QSpinBox(this);
        m_duracion->setRange(1, 180);
        m_duracion->setSuffix(QStringLiteral(" min"));
        m_duracion->setValue(evento.duracion > 0 ? evento.duracion : 10);

        m_usarHoras = new QCheckBox(QStringLiteral("Indicar horas exactas"), this);
        auto* filaHoras = new QWidget(this);
        auto* layHoras = new QHBoxLayout(filaHoras);
        layHoras->setContentsMargins(0, 0, 0, 0);
        m_inicio = new QTimeEdit(evento.inicio.isValid() ? evento.inicio : QTime(8, 0),
                                 this);
        m_fin = new QTimeEdit(evento.fin.isValid() ? evento.fin : QTime(8, 10), this);
        m_inicio->setDisplayFormat(QStringLiteral("HH:mm"));
        m_fin->setDisplayFormat(QStringLiteral("HH:mm"));
        layHoras->addWidget(m_inicio);
        layHoras->addWidget(new QLabel(QStringLiteral("a"), this));
        layHoras->addWidget(m_fin);

        const bool tieneHoras = evento.inicio.isValid() && evento.fin.isValid();
        m_usarHoras->setChecked(tieneHoras);
        m_inicio->setEnabled(tieneHoras);
        m_fin->setEnabled(tieneHoras);
        connect(m_usarHoras, &QCheckBox::toggled, this, [this](bool activo) {
            m_inicio->setEnabled(activo);
            m_fin->setEnabled(activo);
        });

        form->addRow(QStringLiteral("Nombre"), m_nombre);
        form->addRow(QStringLiteral("Después de la franja"), m_posicion);
        form->addRow(QStringLiteral("Duración"), m_duracion);
        form->addRow(QString(), m_usarHoras);
        form->addRow(QStringLiteral("Horas"), filaHoras);
        layout->addLayout(form);

        auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok
                                                 | QDialogButtonBox::Cancel,
                                             this);
        connect(botones, &QDialogButtonBox::accepted, this, [this]() {
            if (m_nombre->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("Evento"),
                                     QStringLiteral("El nombre no puede estar vacío."));
                return;
            }
            if (m_usarHoras->isChecked()) {
                if (m_fin->time() <= m_inicio->time()) {
                    QMessageBox::warning(
                        this, QStringLiteral("Evento"),
                        QStringLiteral("La hora de fin debe ser posterior a la de inicio."));
                    return;
                }
                const int minutos = m_inicio->time().secsTo(m_fin->time()) / 60;
                if (minutos != m_duracion->value()) {
                    QMessageBox::warning(
                        this, QStringLiteral("Evento"),
                        QStringLiteral("La duración no coincide con la diferencia entre "
                                       "las horas (%1 min).")
                            .arg(minutos));
                    return;
                }
            }
            QDialog::accept();
        });
        connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(botones);
    }

    EventoDTO evento() const
    {
        EventoDTO e;
        e.nombre = m_nombre->text().trimmed();
        e.despuesDeSlot = m_posicion->value();
        e.duracion = m_duracion->value();
        if (m_usarHoras->isChecked()) {
            e.inicio = m_inicio->time();
            e.fin = m_fin->time();
        }
        return e;
    }

private:
    QLineEdit* m_nombre = nullptr;
    QSpinBox* m_posicion = nullptr;
    QSpinBox* m_duracion = nullptr;
    QCheckBox* m_usarHoras = nullptr;
    QTimeEdit* m_inicio = nullptr;
    QTimeEdit* m_fin = nullptr;
};

/// Edición de un turno con su lista de eventos. Todo ocurre en memoria: la
/// pestaña de Configuración solo escribe al pulsar Guardar.
class TurnoDialog : public QDialog
{
public:
    TurnoDialog(const TurnoDTO& turno, bool esNuevo,
                const QStringList& nombresExistentes, int duracionMinutos,
                QWidget* parent)
        : QDialog(parent)
        , m_turno(turno)
        , m_esNuevo(esNuevo)
        , m_nombresExistentes(nombresExistentes)
        , m_duracionMinutos(duracionMinutos)
    {
        setWindowTitle(esNuevo ? QStringLiteral("Nuevo turno")
                               : QStringLiteral("Editar turno"));
        setMinimumSize(520, 460);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();

        m_nombre = new QLineEdit(turno.nombre, this);
        m_nombre->setReadOnly(!esNuevo);
        m_inicio = new QTimeEdit(turno.inicio.isValid() ? turno.inicio : QTime(7, 0),
                                 this);
        m_fin = new QTimeEdit(turno.fin.isValid() ? turno.fin : QTime(12, 0), this);
        m_inicio->setDisplayFormat(QStringLiteral("HH:mm"));
        m_fin->setDisplayFormat(QStringLiteral("HH:mm"));
        m_slots = new QSpinBox(this);
        m_slots->setRange(1, 12);
        m_slots->setValue(turno.numSlots > 0 ? turno.numSlots : 5);

        form->addRow(QStringLiteral("Nombre"), m_nombre);
        form->addRow(QStringLiteral("Inicio"), m_inicio);
        form->addRow(QStringLiteral("Fin"), m_fin);
        form->addRow(QStringLiteral("Franjas"), m_slots);
        layout->addLayout(form);

        auto* ayuda = new QLabel(
            QStringLiteral("Los eventos (receso, acto…) se repiten todos los días del "
                           "turno. Un acto semanal no debe modelarse aquí."),
            this);
        ayuda->setWordWrap(true);
        ayuda->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px;"));
        layout->addWidget(ayuda);

        m_tablaEventos = new QTableWidget(0, 5, this);
        m_tablaEventos->setHorizontalHeaderLabels(
            {QStringLiteral("Evento"), QStringLiteral("Después de"),
             QStringLiteral("Orden"), QStringLiteral("Duración"),
             QStringLiteral("Horas")});
        m_tablaEventos->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tablaEventos->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tablaEventos->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tablaEventos->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_tablaEventos->verticalHeader()->setVisible(false);
        layout->addWidget(m_tablaEventos, 1);

        auto* botonesEvento = new QHBoxLayout();
        auto* btnAgregar = new QPushButton(QStringLiteral("Agregar evento"), this);
        auto* btnEditar = new QPushButton(QStringLiteral("Editar evento"), this);
        auto* btnEliminar = new QPushButton(QStringLiteral("Eliminar evento"), this);
        botonesEvento->addWidget(btnAgregar);
        botonesEvento->addWidget(btnEditar);
        botonesEvento->addWidget(btnEliminar);
        botonesEvento->addStretch();
        layout->addLayout(botonesEvento);

        connect(btnAgregar, &QPushButton::clicked, this, &TurnoDialog::agregarEvento);
        connect(btnEditar, &QPushButton::clicked, this, &TurnoDialog::editarEvento);
        connect(btnEliminar, &QPushButton::clicked, this, &TurnoDialog::eliminarEvento);
        connect(m_tablaEventos, &QTableWidget::cellDoubleClicked, this,
                [this](int, int) { editarEvento(); });

        auto* botones = new QDialogButtonBox(QDialogButtonBox::Ok
                                                 | QDialogButtonBox::Cancel,
                                             this);
        connect(botones, &QDialogButtonBox::accepted, this, [this]() {
            if (!validar())
                return;
            QDialog::accept();
        });
        connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(botones);

        m_eventos = turno.eventos;
        recargarEventos();
    }

    TurnoDTO turno() const { return m_turno; }

private:
    int siguienteOrden(int posicion) const
    {
        int maximo = 0;
        for (const EventoDTO& e : m_eventos)
            if (e.despuesDeSlot == posicion)
                maximo = qMax(maximo, e.orden);
        return maximo + 1;
    }

    void recargarEventos()
    {
        std::sort(m_eventos.begin(), m_eventos.end(),
                  [](const EventoDTO& a, const EventoDTO& b) {
                      if (a.despuesDeSlot != b.despuesDeSlot)
                          return a.despuesDeSlot < b.despuesDeSlot;
                      return a.orden < b.orden;
                  });
        m_tablaEventos->setRowCount(m_eventos.size());
        for (int r = 0; r < m_eventos.size(); ++r) {
            const EventoDTO& e = m_eventos[r];
            auto* nombre = new QTableWidgetItem(e.nombre);
            auto* posicion = new QTableWidgetItem(QString::number(e.despuesDeSlot));
            auto* orden = new QTableWidgetItem(QString::number(e.orden));
            auto* duracion = new QTableWidgetItem(
                QStringLiteral("%1 min").arg(e.duracion));
            auto* horas = new QTableWidgetItem(
                e.inicio.isValid() && e.fin.isValid()
                    ? QStringLiteral("%1–%2")
                          .arg(e.inicio.toString(QStringLiteral("HH:mm")),
                               e.fin.toString(QStringLiteral("HH:mm")))
                    : QStringLiteral("—"));
            for (QTableWidgetItem* item : {nombre, posicion, orden, duracion, horas})
                item->setTextAlignment(Qt::AlignCenter);
            m_tablaEventos->setItem(r, 0, nombre);
            m_tablaEventos->setItem(r, 1, posicion);
            m_tablaEventos->setItem(r, 2, orden);
            m_tablaEventos->setItem(r, 3, duracion);
            m_tablaEventos->setItem(r, 4, horas);
        }
    }

    void agregarEvento()
    {
        EventoDialog dialogo(EventoDTO{}, m_slots->value(), this);
        if (dialogo.exec() != QDialog::Accepted)
            return;

        EventoDTO e = dialogo.evento();
        e.orden = siguienteOrden(e.despuesDeSlot);
        m_eventos.append(e);
        recargarEventos();
    }

    void editarEvento()
    {
        const int fila = m_tablaEventos->currentRow();
        if (fila < 0 || fila >= m_eventos.size())
            return;

        EventoDialog dialogo(m_eventos[fila], m_slots->value(), this);
        if (dialogo.exec() != QDialog::Accepted)
            return;

        EventoDTO e = dialogo.evento();
        const EventoDTO anterior = m_eventos[fila];
        m_eventos.removeAt(fila);
        // Si cambió de posición, se coloca al final de su nueva posición.
        if (e.despuesDeSlot != anterior.despuesDeSlot)
            e.orden = siguienteOrden(e.despuesDeSlot);
        else
            e.orden = anterior.orden;
        m_eventos.append(e);
        recargarEventos();
    }

    void eliminarEvento()
    {
        const int fila = m_tablaEventos->currentRow();
        if (fila < 0 || fila >= m_eventos.size())
            return;
        m_eventos.removeAt(fila);
        recargarEventos();
    }

    bool validar()
    {
        const QString nombre = m_nombre->text().trimmed();
        if (nombre.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Turno"),
                                 QStringLiteral("El nombre no puede estar vacío."));
            return false;
        }
        if (m_esNuevo && m_nombresExistentes.contains(nombre)) {
            QMessageBox::warning(this, QStringLiteral("Turno"),
                                 QStringLiteral("Ya existe un turno con ese nombre."));
            return false;
        }
        if (m_inicio->time() >= m_fin->time()) {
            QMessageBox::warning(
                this, QStringLiteral("Turno"),
                QStringLiteral("La hora de inicio debe ser anterior a la de fin."));
            return false;
        }

        TurnoDTO t;
        t.nombre = nombre;
        t.inicio = m_inicio->time();
        t.fin = m_fin->time();
        t.numSlots = m_slots->value();
        t.eventos = m_eventos;

        for (const EventoDTO& e : t.eventos) {
            if (e.despuesDeSlot < 1 || e.despuesDeSlot > t.numSlots) {
                QMessageBox::warning(
                    this, QStringLiteral("Evento"),
                    QStringLiteral("El evento «%1» está en la posición %2, fuera del "
                                   "rango 1–%3.")
                        .arg(e.nombre)
                        .arg(e.despuesDeSlot)
                        .arg(t.numSlots));
                return false;
            }
        }

        const QString errorEncaje = errorDeEncaje(t, m_duracionMinutos);
        if (!errorEncaje.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Turno incompatible"), errorEncaje);
            return false;
        }
        for (const EventoDTO& e : t.eventos) {
            if (e.inicio.isValid() && e.fin.isValid()
                && !eventoDentroDeVentana(e, t, e.despuesDeSlot, m_duracionMinutos)) {
                QMessageBox::warning(
                    this, QStringLiteral("Evento fuera de ventana"),
                    QStringLiteral("El evento «%1» no cabe en la ventana de su posición.")
                        .arg(e.nombre));
                return false;
            }
        }
        if (haySolapeCronologico(t.eventos)) {
            QMessageBox::warning(
                this, QStringLiteral("Eventos solapados"),
                QStringLiteral("Los eventos se solapan o van en orden cronológico "
                               "invertido."));
            return false;
        }

        m_turno = t;
        return true;
    }

    TurnoDTO m_turno;
    bool m_esNuevo = true;
    QStringList m_nombresExistentes;
    int m_duracionMinutos = 35;

    QLineEdit* m_nombre = nullptr;
    QTimeEdit* m_inicio = nullptr;
    QTimeEdit* m_fin = nullptr;
    QSpinBox* m_slots = nullptr;
    QTableWidget* m_tablaEventos = nullptr;
    QVector<EventoDTO> m_eventos;
};

} // namespace

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle("Configuración del Sistema");
    setFixedSize(560, 480);

    setWindowModality(Qt::ApplicationModal);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(20, 20, 20, 20);

    QHBoxLayout *headerLayout = new QHBoxLayout();
    QLabel *titleLabel = new QLabel("⚙️ Configuración del Sistema", this);
    titleLabel->setStyleSheet("font-size: 18px; font-weight: bold;");
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();
    mainLayout->addLayout(headerLayout);

    QTabWidget *tabWidget = new QTabWidget(this);
    tabWidget->setStyleSheet("QTabWidget::pane { border-top: 1px solid #e2e8f0; }");

    // ── Preferencias generales ────────────────────────────────────────────
    QWidget *generalTab = new QWidget();
    QVBoxLayout *generalLayout = new QVBoxLayout(generalTab);
    generalLayout->setContentsMargins(10, 20, 10, 10);

    QHBoxLayout *themeRow = new QHBoxLayout();
    QVBoxLayout *themeTextLayout = new QVBoxLayout();

    QLabel *themeTitle = new QLabel("Modo Oscuro", this);
    themeTitle->setStyleSheet("font-weight: bold; font-size: 14px;");
    QLabel *themeDesc = new QLabel("Apariencia de la interfaz", this);
    themeDesc->setStyleSheet("color: #64748b; font-size: 12px;");

    themeTextLayout->addWidget(themeTitle);
    themeTextLayout->addWidget(themeDesc);
    themeTextLayout->setSpacing(2);

    m_darkModeSwitch = new ToggleSwitch(this);

    // USAR QSettings PARA PERSISTIR EL TEMA
    QSettings settings(kOrganizacion, kAplicacion);
    m_temaInicial = settings.value("darkMode", false).toBool();
    m_darkModeSwitch->setChecked(m_temaInicial);

    // CONEXIÓN: Al mover el switch, SOLO actualiza vista previa (no guarda)
    connect(m_darkModeSwitch, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_updatingFromSettings) return; // Si el cambio viene del sistema, lo ignoramos

        // 1. BLOQUEO: Desactivamos el botón temporalmente para evitar que el usuario haga "spam" de clics
        m_darkModeSwitch->setEnabled(false);

        // 2. DIBUJO INMEDIATO: Forzamos al botón a actualizar su propia bolita a la nueva posición
        m_darkModeSwitch->repaint();

        // 3. PAUSA RESPONSIVA: Le damos a Windows 50 milisegundos (aprox 3 fotogramas)
        // para que empuje el dibujo del botón a la pantalla ANTES de congelar el programa cargando el modo oscuro.
        QTimer::singleShot(50, this, [this, checked]() {
            emit themeChanged(checked); // Aplica todo el código pesado de los colores

            // 4. LIBERACIÓN: El modo oscuro ya cargó, volvemos a habilitar el botón
            m_darkModeSwitch->setEnabled(true);
        });
    });

    themeRow->addLayout(themeTextLayout);
    themeRow->addStretch();
    themeRow->addWidget(m_darkModeSwitch);

    generalLayout->addLayout(themeRow);
    generalLayout->addStretch();

    // ── Avanzado: generación de horarios ──────────────────────────────────
    QWidget *avanzadoTab = new QWidget();
    QVBoxLayout *avanzadoLayout = new QVBoxLayout(avanzadoTab);
    avanzadoLayout->setContentsMargins(10, 20, 10, 10);
    avanzadoLayout->setSpacing(14);

    QFormLayout *form = new QFormLayout();
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_spinDuracion = new QSpinBox(avanzadoTab);
    m_spinDuracion->setRange(30, 90);
    m_spinDuracion->setSuffix(" min");
    m_spinDuracion->setValue(35);

    auto *diasWidget = new QWidget(avanzadoTab);
    auto *diasLayout = new QHBoxLayout(diasWidget);
    diasLayout->setContentsMargins(0, 0, 0, 0);
    diasLayout->setSpacing(10);
    const QStringList nombresDias = {QStringLiteral("Lun"), QStringLiteral("Mar"),
                                     QStringLiteral("Mié"), QStringLiteral("Jue"),
                                     QStringLiteral("Vie"), QStringLiteral("Sáb")};
    for (int i = 0; i < PreferenciasGeneracion::kDiasMaximo; ++i) {
        m_checksDias[i] = new QCheckBox(nombresDias[i], diasWidget);
        m_checksDias[i]->setObjectName(QStringLiteral("DiaCheck%1").arg(i + 1));
        m_checksDias[i]->setCursor(Qt::PointingHandCursor);
        diasLayout->addWidget(m_checksDias[i]);
        connect(m_checksDias[i], &QCheckBox::toggled, this,
                [this, i](bool marcado) { marcarDiasContiguos(i, marcado); });
    }
    diasLayout->addStretch();

    m_comboMaxAnios = new QComboBox(avanzadoTab);
    m_comboMaxAnios->setObjectName(QStringLiteral("maxAniosCombo"));
    m_comboMaxAnios->addItem("Hasta 5to año (liceos regulares)",
                             PreferenciasGeneracion::kMaxAniosMinimo);
    m_comboMaxAnios->addItem("Hasta 6to año (liceos técnicos)",
                             PreferenciasGeneracion::kMaxAniosMaximo);
    m_comboMaxAnios->setToolTip(
        "Controla hasta qué año se pueden crear cursos en «Años y secciones».");

    m_checkAulaFija = new QCheckBox(
        "Usar el aula fija asignada a cada curso", avanzadoTab);
    m_checkAulaFija->setChecked(true);

    form->addRow("Duración de la hora académica (bloque)", m_spinDuracion);
    form->addRow("Días a planificar", diasWidget);
    form->addRow("Año máximo permitido", m_comboMaxAnios);
    form->addRow(QString(), m_checkAulaFija);

    avanzadoLayout->addLayout(form);

    QLabel *ayuda = new QLabel(
        "Estos valores se usan al generar el horario y al guardar un preset. "
        "Los días se marcan como un tramo contiguo desde el lunes y nunca "
        "incluyen domingo. La duración es global y se comprueba contra la "
        "ventana de cada turno; las franjas por día se calculan sumando las de "
        "los turnos. El año máximo limita la creación de cursos en «Años y "
        "secciones».",
        avanzadoTab);
    ayuda->setWordWrap(true);
    ayuda->setStyleSheet("color: #64748b; font-size: 12px;");
    avanzadoLayout->addWidget(ayuda);
    avanzadoLayout->addStretch();

    tabWidget->addTab(generalTab, "Preferencias Generales");
    tabWidget->addTab(avanzadoTab, "Avanzado");
    tabWidget->addTab(crearTabTurnos(), "Turnos");
    mainLayout->addWidget(tabWidget);

    QHBoxLayout *buttonsLayout = new QHBoxLayout();
    buttonsLayout->addStretch();

    QPushButton *btnDescartar = new QPushButton("Descartar", this);
    btnDescartar->setStyleSheet("padding: 8px 16px; border: 1px solid #cbd5e1; border-radius: 4px; background: white; color: #475569;");
    btnDescartar->setCursor(Qt::PointingHandCursor);
    connect(btnDescartar, &QPushButton::clicked, this, &SettingsDialog::cancelarCambios);

    QPushButton *btnGuardar = new QPushButton("Guardar Configuración", this);
    btnGuardar->setObjectName(QStringLiteral("SettingsSaveButton"));
    btnGuardar->setStyleSheet("padding: 8px 16px; border: none; border-radius: 4px; background: #243c8a; color: white; font-weight: bold;");
    btnGuardar->setCursor(Qt::PointingHandCursor);
    connect(btnGuardar, &QPushButton::clicked, this, [this]() {
        QSettings settings(kOrganizacion, kAplicacion);
        if (!guardarConfiguracionAvanzada())
            return;
        if (!guardarTurnosEnNucleo())
            return;
        settings.setValue("darkMode", m_darkModeSwitch->isChecked());
        PreferenciasGeneracion::guardarDias(diasSeleccionados());
        settings.setValue("generacion/aulaFija", m_checkAulaFija->isChecked());
        PreferenciasGeneracion::guardarMaxAnios(m_comboMaxAnios->currentData().toInt());
        accept();
    });

    buttonsLayout->addWidget(btnDescartar);
    buttonsLayout->addWidget(btnGuardar);
    mainLayout->addLayout(buttonsLayout);

    // Días y aula fija son preferencias de la interfaz (QSettings); la duración
    // se lee del núcleo cuando se inyecta con `setNucleoDatos`.
    QSettings settingsUi(kOrganizacion, kAplicacion);
    const int diasIniciales = PreferenciasGeneracion::dias();
    for (int i = 0; i < PreferenciasGeneracion::kDiasMaximo; ++i) {
        const QSignalBlocker blocker(m_checksDias[i]);
        m_checksDias[i]->setChecked(i < diasIniciales);
    }
    m_checkAulaFija->setChecked(settingsUi.value("generacion/aulaFija", true).toBool());

    const int maxAnios = PreferenciasGeneracion::maxAnios();
    const int indiceMax = m_comboMaxAnios->findData(maxAnios);
    if (indiceMax >= 0)
        m_comboMaxAnios->setCurrentIndex(indiceMax);
}

bool SettingsDialog::isDarkMode() const {
    return m_darkModeSwitch->isChecked();
}

void SettingsDialog::setNucleoDatos(NucleoDatos* nucleo) {
    m_nucleo = nucleo;
    if (!m_nucleo)
        return;
    if (const auto config = m_nucleo->configuracionHoraria(); config.ok)
        m_spinDuracion->setValue(qBound(30, config.valor.duracionMinutos, 90));

    if (const auto turnos = m_nucleo->listarTurnos(); turnos.ok) {
        m_turnos = turnos.valor;
        m_turnosModificados = false;
        recargarTablaTurnos();
    }
}

bool SettingsDialog::guardarConfiguracionAvanzada() {
    if (!m_nucleo)
        return true;

    const int duracion = m_spinDuracion->value();

    // La duración debe encajar en TODOS los turnos y en la ventana de cada
    // evento: el generador la aplica siempre y un valor incompatible dejaría
    // la generación inválida. Si el usuario está editando turnos, se validan
    // los nuevos (aún no están en la base).
    QVector<TurnoDTO> turnosAValidar;
    if (m_turnosModificados) {
        turnosAValidar = m_turnos;
    } else if (const auto turnos = m_nucleo->listarTurnos(); turnos.ok) {
        turnosAValidar = turnos.valor;
    }
    for (const TurnoDTO& turno : turnosAValidar) {
        const QString error = errorDeEncaje(turno, duracion);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, "Duración incompatible", error);
            return false;
        }
        for (const EventoDTO& evento : turno.eventos) {
            if (!eventoDentroDeVentana(evento, turno, evento.despuesDeSlot, duracion)) {
                QMessageBox::warning(
                    this, "Duración incompatible",
                    QStringLiteral("El evento «%1» del turno «%2» no cabe en su "
                                   "franja con una hora académica de %3 min. "
                                   "Ajuste la duración o el horario del evento.")
                        .arg(evento.nombre, turno.nombre)
                        .arg(duracion));
                return false;
            }
        }
    }

    const auto guardado = m_nucleo->guardarConfiguracionHoraria(duracion);
    if (!guardado.ok) {
        QMessageBox::warning(this, "No se pudo guardar la duración",
                             guardado.mensajeError);
        return false;
    }
    return true;
}

QWidget* SettingsDialog::crearTabTurnos()
{
    auto* tab = new QWidget();
    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(10, 20, 10, 10);
    layout->setSpacing(12);

    auto* ayuda = new QLabel(
        QStringLiteral("Los turnos y sus eventos se editan aquí. Los cambios se "
                       "guardan al pulsar «Guardar Configuración»; «Descartar» los "
                       "revierte. Los eventos se repiten todos los días del turno."),
        tab);
    ayuda->setWordWrap(true);
    ayuda->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px;"));
    layout->addWidget(ayuda);

    m_tablaTurnos = new QTableWidget(0, 5, tab);
    m_tablaTurnos->setObjectName(QStringLiteral("TurnosTable"));
    m_tablaTurnos->setHorizontalHeaderLabels(
        {QStringLiteral("Turno"), QStringLiteral("Inicio"), QStringLiteral("Fin"),
         QStringLiteral("Franjas"), QStringLiteral("Eventos")});
    m_tablaTurnos->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tablaTurnos->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tablaTurnos->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tablaTurnos->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tablaTurnos->verticalHeader()->setVisible(false);
    layout->addWidget(m_tablaTurnos, 1);

    auto* botones = new QHBoxLayout();
    auto* btnAgregar = new QPushButton(QStringLiteral("Agregar turno"), tab);
    auto* btnEditar = new QPushButton(QStringLiteral("Editar turno"), tab);
    auto* btnEliminar = new QPushButton(QStringLiteral("Eliminar turno"), tab);
    botones->addWidget(btnAgregar);
    botones->addWidget(btnEditar);
    botones->addWidget(btnEliminar);
    botones->addStretch();
    layout->addLayout(botones);

    connect(btnAgregar, &QPushButton::clicked, this, &SettingsDialog::agregarTurno);
    connect(btnEditar, &QPushButton::clicked, this, &SettingsDialog::editarTurno);
    connect(btnEliminar, &QPushButton::clicked, this, &SettingsDialog::eliminarTurno);
    connect(m_tablaTurnos, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { editarTurno(); });

    return tab;
}

void SettingsDialog::recargarTablaTurnos()
{
    if (!m_tablaTurnos)
        return;

    m_tablaTurnos->setRowCount(m_turnos.size());
    for (int fila = 0; fila < m_turnos.size(); ++fila) {
        const TurnoDTO& turno = m_turnos[fila];
        const auto crear = [](const QString& texto) {
            auto* item = new QTableWidgetItem(texto);
            item->setTextAlignment(Qt::AlignCenter);
            return item;
        };

        m_tablaTurnos->setItem(fila, 0, crear(turno.nombre));
        m_tablaTurnos->setItem(
            fila, 1, crear(turno.inicio.toString(QStringLiteral("HH:mm"))));
        m_tablaTurnos->setItem(
            fila, 2, crear(turno.fin.toString(QStringLiteral("HH:mm"))));
        m_tablaTurnos->setItem(fila, 3, crear(QString::number(turno.numSlots)));

        QStringList eventos;
        for (const EventoDTO& evento : turno.eventos)
            eventos << evento.nombre;
        m_tablaTurnos->setItem(
            fila, 4, crear(eventos.isEmpty() ? QStringLiteral("—")
                                             : eventos.join(QStringLiteral(", "))));
    }
}

bool SettingsDialog::turnoSeleccionado(int* fila)
{
    if (!m_tablaTurnos)
        return false;
    const int actual = m_tablaTurnos->currentRow();
    if (actual < 0 || actual >= m_turnos.size()) {
        QMessageBox::information(this, QStringLiteral("Turnos"),
                                 QStringLiteral("Selecciona un turno de la tabla."));
        return false;
    }
    *fila = actual;
    return true;
}

void SettingsDialog::agregarTurno()
{
    TurnoDTO nuevo;
    nuevo.inicio = QTime(7, 0);
    nuevo.fin = QTime(12, 0);
    nuevo.numSlots = 5;

    QStringList nombres;
    for (const TurnoDTO& turno : m_turnos)
        nombres << turno.nombre;

    TurnoDialog dialogo(nuevo, true, nombres, m_spinDuracion->value(), this);
    if (dialogo.exec() != QDialog::Accepted)
        return;

    m_turnos.append(dialogo.turno());
    m_turnosModificados = true;
    recargarTablaTurnos();
    m_tablaTurnos->selectRow(m_turnos.size() - 1);
}

void SettingsDialog::editarTurno()
{
    int fila = -1;
    if (!turnoSeleccionado(&fila))
        return;

    TurnoDialog dialogo(m_turnos[fila], false, {}, m_spinDuracion->value(), this);
    if (dialogo.exec() != QDialog::Accepted)
        return;

    m_turnos[fila] = dialogo.turno();
    m_turnosModificados = true;
    recargarTablaTurnos();
    m_tablaTurnos->selectRow(fila);
}

void SettingsDialog::eliminarTurno()
{
    int fila = -1;
    if (!turnoSeleccionado(&fila))
        return;

    const QString nombre = m_turnos[fila].nombre;
    if (turnoTieneCursos(nombre)) {
        QMessageBox::warning(
            this, QStringLiteral("Turno con cursos"),
            QStringLiteral("No se puede eliminar el turno «%1»: tiene cursos "
                           "asignados.")
                .arg(nombre));
        return;
    }

    if (QMessageBox::question(
            this, QStringLiteral("Eliminar turno"),
            QStringLiteral("¿Eliminar el turno «%1» y todos sus eventos?").arg(nombre),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;

    m_turnos.removeAt(fila);
    m_turnosModificados = true;
    recargarTablaTurnos();
}

bool SettingsDialog::turnoTieneCursos(const QString& nombre) const
{
    if (!m_nucleo)
        return false;
    const auto cursos = m_nucleo->listarCursos();
    if (!cursos.ok)
        return false;
    for (const CursoDTO& curso : cursos.valor)
        if (curso.turno == nombre)
            return true;
    return false;
}

bool SettingsDialog::guardarTurnosEnNucleo()
{
    if (!m_nucleo || !m_turnosModificados)
        return true;

    const auto resultado = m_nucleo->guardarTurnos(m_turnos);
    if (!resultado.ok) {
        QMessageBox::warning(this, QStringLiteral("No se pudieron guardar los turnos"),
                             resultado.mensajeError);
        return false;
    }

    m_turnos = resultado.valor;
    m_turnosModificados = false;
    recargarTablaTurnos();
    return true;
}

void SettingsDialog::marcarDiasContiguos(int indice, bool marcado)
{
    if (indice < 0 || indice >= PreferenciasGeneracion::kDiasMaximo)
        return;

    for (int i = 0; i < PreferenciasGeneracion::kDiasMaximo; ++i) {
        const QSignalBlocker blocker(m_checksDias[i]);
        if (marcado)
            m_checksDias[i]->setChecked(i <= indice ? true : m_checksDias[i]->isChecked());
        else
            m_checksDias[i]->setChecked(i >= indice ? false : m_checksDias[i]->isChecked());
    }

    // La semana siempre empieza en lunes: no se permite dejarla vacía.
    if (!m_checksDias[0]->isChecked()) {
        const QSignalBlocker blocker(m_checksDias[0]);
        m_checksDias[0]->setChecked(true);
    }
}

int SettingsDialog::diasSeleccionados() const
{
    int dias = 0;
    for (int i = 0; i < PreferenciasGeneracion::kDiasMaximo; ++i)
        if (m_checksDias[i] && m_checksDias[i]->isChecked())
            dias = i + 1;
    return dias;
}

void SettingsDialog::cancelarCambios() {
    // Si descarta, revertimos el tema al estado original y actualizamos visualmente el switch
    m_updatingFromSettings = true;
    emit themeChanged(m_temaInicial);
    m_darkModeSwitch->blockSignals(true);
    m_darkModeSwitch->setChecked(m_temaInicial);
    m_darkModeSwitch->blockSignals(false);
    m_updatingFromSettings = false;
    reject();
}
