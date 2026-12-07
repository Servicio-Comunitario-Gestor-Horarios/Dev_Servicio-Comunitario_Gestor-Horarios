#include "settings_dialog.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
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

#include "dialogs/schedule_theme.hpp"
#include "frontend/preferencias_generacion.hpp"
#include "services/turno_visual.hpp"
#include "widgets/turno_timeline_widget.hpp"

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
        // 0 = antes de la primera franja (acto cívico de entrada); 1..N = tras esa franja.
        m_posicion->setRange(0, qMax(1, numSlots));
        m_posicion->setSpecialValueText(QStringLiteral("Antes de la primera franja"));
        const bool esNuevo = evento.id < 0 && evento.nombre.isEmpty();
        m_posicion->setValue(esNuevo ? 1 : evento.despuesDeSlot);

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
        form->addRow(QStringLiteral("Posición del evento"), m_posicion);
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
        setMinimumSize(940, 620);

        auto* layout = new QVBoxLayout(this);
        auto* columnas = new QHBoxLayout();
        auto* izquierda = new QVBoxLayout();
        auto* derecha = new QVBoxLayout();

        auto* form = new QFormLayout();
        m_nombre = new QLineEdit(turno.nombre, this);
        m_nombre->setObjectName(QStringLiteral("TurnoNombre"));
        m_nombre->setReadOnly(!esNuevo);
        m_inicio = new QTimeEdit(turno.inicio.isValid() ? turno.inicio : QTime(7, 0),
                                 this);
        m_inicio->setObjectName(QStringLiteral("TurnoInicio"));
        m_fin = new QTimeEdit(turno.fin.isValid() ? turno.fin : QTime(12, 0), this);
        m_fin->setObjectName(QStringLiteral("TurnoFin"));
        m_inicio->setDisplayFormat(QStringLiteral("HH:mm"));
        m_fin->setDisplayFormat(QStringLiteral("HH:mm"));
        m_slots = new QSpinBox(this);
        m_slots->setObjectName(QStringLiteral("TurnoFranjas"));
        m_slots->setRange(1, 12);
        m_slots->setValue(turno.numSlots > 0 ? turno.numSlots : 5);

        form->addRow(QStringLiteral("Nombre"), m_nombre);
        form->addRow(QStringLiteral("Inicio"), m_inicio);
        form->addRow(QStringLiteral("Fin"), m_fin);
        form->addRow(QStringLiteral("Franjas"), m_slots);

        auto* formatoHoras = new QLabel(
            QStringLiteral("Formato 24 h (HH:mm): por ejemplo, 13:00 y no 1:00 p. m."), this);
        formatoHoras->setObjectName(QStringLiteral("TurnoFormato24h"));
        formatoHoras->setWordWrap(true);
        formatoHoras->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px;"));
        izquierda->addLayout(form);
        izquierda->addWidget(formatoHoras);

        auto* ayuda = new QLabel(
            QStringLiteral("Los eventos (receso, acto…) se repiten todos los días del "
                           "turno. Un acto semanal no debe modelarse aquí."),
            this);
        ayuda->setWordWrap(true);
        ayuda->setStyleSheet(QStringLiteral("color: #64748b; font-size: 12px;"));
        izquierda->addWidget(ayuda);

        m_tablaEventos = new QTableWidget(0, 6, this);
        m_tablaEventos->setHorizontalHeaderLabels(
            {QStringLiteral("Evento"), QStringLiteral("Después de"),
             QStringLiteral("Orden"), QStringLiteral("Duración"),
             QStringLiteral("Horas reales"), QStringLiteral("Horas indicadas")});
        m_tablaEventos->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tablaEventos->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tablaEventos->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tablaEventos->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_tablaEventos->verticalHeader()->setVisible(false);
        izquierda->addWidget(m_tablaEventos, 1);

        auto* botonesEvento = new QHBoxLayout();
        auto* btnAgregar = new QPushButton(QStringLiteral("Agregar evento"), this);
        auto* btnEditar = new QPushButton(QStringLiteral("Editar evento"), this);
        auto* btnEliminar = new QPushButton(QStringLiteral("Eliminar evento"), this);
        botonesEvento->addWidget(btnAgregar);
        botonesEvento->addWidget(btnEditar);
        botonesEvento->addWidget(btnEliminar);
        botonesEvento->addStretch();
        izquierda->addLayout(botonesEvento);

        auto* tituloPrevia = new QLabel(QStringLiteral("Vista previa"), this);
        tituloPrevia->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 14px;"));
        derecha->addWidget(tituloPrevia);

        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        m_preview = new TurnoTimelineWidget(scroll);
        m_preview->setObjectName(QStringLiteral("TurnoPreview"));
        scroll->setWidget(m_preview);
        scroll->setMinimumHeight(300);
        derecha->addWidget(scroll, 1);

        m_estadoFrame = new QFrame(this);
        m_estadoFrame->setObjectName(QStringLiteral("TurnoEstado"));
        auto* estadoLayout = new QVBoxLayout(m_estadoFrame);
        estadoLayout->setContentsMargins(14, 12, 14, 12);
        estadoLayout->setSpacing(4);
        m_estadoTitulo = new QLabel(m_estadoFrame);
        m_estadoTitulo->setObjectName(QStringLiteral("TurnoEstadoTitulo"));
        m_estadoResumen = new QLabel(m_estadoFrame);
        m_estadoResumen->setObjectName(QStringLiteral("TurnoEstadoResumen"));
        m_estadoProblemas = new QLabel(m_estadoFrame);
        m_estadoProblemas->setObjectName(QStringLiteral("TurnoEstadoProblemas"));
        m_estadoProblemas->setWordWrap(true);
        m_estadoProblemas->setTextFormat(Qt::RichText);
        estadoLayout->addWidget(m_estadoTitulo);
        estadoLayout->addWidget(m_estadoResumen);
        estadoLayout->addWidget(m_estadoProblemas);
        derecha->addWidget(m_estadoFrame);

        columnas->addLayout(izquierda, 3);
        columnas->addLayout(derecha, 2);
        layout->addLayout(columnas, 1);

        connect(btnAgregar, &QPushButton::clicked, this, &TurnoDialog::agregarEvento);
        connect(btnEditar, &QPushButton::clicked, this, &TurnoDialog::editarEvento);
        connect(btnEliminar, &QPushButton::clicked, this, &TurnoDialog::eliminarEvento);
        connect(m_tablaEventos, &QTableWidget::cellDoubleClicked, this,
                [this](int, int) { editarEvento(); });

        m_botones = new QDialogButtonBox(QDialogButtonBox::Ok
                                             | QDialogButtonBox::Cancel,
                                         this);
        m_botones->setObjectName(QStringLiteral("TurnoBotones"));
        connect(m_botones, &QDialogButtonBox::accepted, this, [this]() {
            if (!validar())
                return;
            QDialog::accept();
        });
        connect(m_botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(m_botones);

        connect(m_nombre, &QLineEdit::textChanged, this, [this]() { refrescar(); });
        connect(m_inicio, &QTimeEdit::timeChanged, this,
                [this](const QTime&) { refrescar(); });
        connect(m_fin, &QTimeEdit::timeChanged, this,
                [this](const QTime&) { refrescar(); });
        connect(m_slots, qOverload<int>(&QSpinBox::valueChanged), this,
                [this](int) { refrescar(); });

        m_eventos = turno.eventos;
        refrescar();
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

    TurnoDTO turnoDesdeFormulario() const
    {
        TurnoDTO t;
        t.nombre = m_nombre->text().trimmed();
        t.inicio = m_inicio->time();
        t.fin = m_fin->time();
        t.numSlots = m_slots->value();
        t.eventos = m_eventos;
        return t;
    }

    void refrescar()
    {
        if (!m_preview || !m_tablaEventos)
            return;

        m_eventos = TurnoVisual::eventosOrdenados(m_eventos);
        TurnoDTO t = turnoDesdeFormulario();
        TurnoVisual::Estado estado = TurnoVisual::construir(t, m_duracionMinutos);
        if (m_esNuevo && m_nombresExistentes.contains(t.nombre)) {
            estado.problemas.append(
                TurnoVisual::Problema{TurnoVisual::Severidad::Error,
                                      QStringLiteral("Ya existe un turno con ese nombre."),
                                      -1});
            estado.severidad = TurnoVisual::Severidad::Error;
        }

        m_estado = estado;
        m_preview->setEstado(m_estado);
        repintarEventos();
        actualizarPanelEstado();
    }

    void repintarEventos()
    {
        const ScheduleTheme::Palette pal = ScheduleTheme::current();
        m_tablaEventos->setRowCount(m_eventos.size());

        for (int i = 0; i < m_eventos.size(); ++i) {
            const EventoDTO& e = m_eventos[i];

            const TurnoVisual::Bloque* bloque = nullptr;
            for (const TurnoVisual::Bloque& b : m_estado.bloques)
                if (b.tipo == TurnoVisual::TipoBloque::Evento
                    && b.indiceEvento == i) {
                    bloque = &b;
                    break;
                }

            QVector<TurnoVisual::Problema> problemasEvento;
            for (const TurnoVisual::Problema& p : m_estado.problemas)
                if (p.indiceEvento == i)
                    problemasEvento.append(p);

            TurnoVisual::Severidad severidad =
                bloque ? bloque->severidad : TurnoVisual::Severidad::Ok;
            for (const TurnoVisual::Problema& p : problemasEvento) {
                if (p.severidad == TurnoVisual::Severidad::Error)
                    severidad = TurnoVisual::Severidad::Error;
                else if (p.severidad == TurnoVisual::Severidad::Aviso
                         && severidad != TurnoVisual::Severidad::Error)
                    severidad = TurnoVisual::Severidad::Aviso;
            }

            const QString horasReales =
                bloque && bloque->inicio.isValid()
                    ? QStringLiteral("%1–%2")
                          .arg(bloque->inicio.toString(QStringLiteral("HH:mm")),
                               bloque->fin.toString(QStringLiteral("HH:mm")))
                    : QStringLiteral("—");
            const QString horasIndicadas =
                e.inicio.isValid() && e.fin.isValid()
                    ? QStringLiteral("%1–%2")
                          .arg(e.inicio.toString(QStringLiteral("HH:mm")),
                               e.fin.toString(QStringLiteral("HH:mm")))
                    : QStringLiteral("—");

            const auto crear = [](const QString& texto) {
                auto* item = new QTableWidgetItem(texto);
                item->setTextAlignment(Qt::AlignCenter);
                return item;
            };

            auto* nombre = crear(e.nombre);
            auto* posicion = crear(e.despuesDeSlot == 0
                                       ? QStringLiteral("Antes de la 1.ª")
                                       : QString::number(e.despuesDeSlot));
            auto* orden = crear(QString::number(e.orden));
            auto* duracion = crear(QStringLiteral("%1 min").arg(e.duracion));
            auto* reales = crear(horasReales);
            auto* indicadas = crear(horasIndicadas);

            QString tooltip = bloque ? bloque->detalle : QString();
            for (const TurnoVisual::Problema& p : problemasEvento) {
                if (!tooltip.isEmpty())
                    tooltip += QLatin1Char('\n');
                tooltip += QStringLiteral("• ") + p.mensaje;
            }
            const QVector<QTableWidgetItem*> items = {
                nombre, posicion, orden, duracion, reales, indicadas};
            for (QTableWidgetItem* item : items)
                if (!tooltip.isEmpty())
                    item->setToolTip(tooltip);

            if (severidad != TurnoVisual::Severidad::Ok) {
                const QColor color = severidad == TurnoVisual::Severidad::Error
                                         ? QColor(pal.danger)
                                         : QColor(pal.warning);
                const QColor fondo(color.red(), color.green(), color.blue(), 32);
                for (QTableWidgetItem* item : items)
                    item->setBackground(fondo);
            }

            m_tablaEventos->setItem(i, 0, nombre);
            m_tablaEventos->setItem(i, 1, posicion);
            m_tablaEventos->setItem(i, 2, orden);
            m_tablaEventos->setItem(i, 3, duracion);
            m_tablaEventos->setItem(i, 4, reales);
            m_tablaEventos->setItem(i, 5, indicadas);
        }
    }

    void actualizarPanelEstado()
    {
        const ScheduleTheme::Palette pal = ScheduleTheme::current();

        QString color;
        QString titulo;
        switch (m_estado.severidad) {
        case TurnoVisual::Severidad::Ok:
            color = pal.success;
            titulo = QStringLiteral("Turno válido");
            break;
        case TurnoVisual::Severidad::Aviso:
            color = pal.warning;
            titulo = QStringLiteral("Revisar");
            break;
        case TurnoVisual::Severidad::Error:
            color = pal.danger;
            titulo = QStringLiteral("No se puede guardar");
            break;
        }

        m_estadoTitulo->setText(titulo);
        m_estadoTitulo->setStyleSheet(
            QStringLiteral("font-size: 14px; font-weight: 700; color: %1;").arg(color));

        const QString resumenMargen =
            m_estado.margenMinutos >= 0
                ? QStringLiteral("margen %1 min").arg(m_estado.margenMinutos)
                : QStringLiteral("faltan %1 min").arg(-m_estado.margenMinutos);
        m_estadoResumen->setText(
            QStringLiteral("%1 franjas · %2 eventos · %3")
                .arg(m_slots->value())
                .arg(m_eventos.size())
                .arg(resumenMargen));
        m_estadoResumen->setStyleSheet(
            QStringLiteral("font-size: 12px; color: %1;").arg(pal.textMuted));

        QStringList problemas;
        for (const TurnoVisual::Problema& p : m_estado.problemas)
            problemas << QStringLiteral("• ") + p.mensaje.toHtmlEscaped();
        m_estadoProblemas->setText(problemas.join(QStringLiteral("<br/>")));
        m_estadoProblemas->setVisible(!problemas.isEmpty());

        m_estadoFrame->setStyleSheet(
            QStringLiteral("QFrame#TurnoEstado { background: %1; border: 1px solid %2;"
                           " border-radius: 10px; } QLabel { background: transparent; }")
                .arg(pal.surface2, color));

        if (auto* ok = m_botones->button(QDialogButtonBox::Ok)) {
            ok->setEnabled(m_estado.valido());
            ok->setToolTip(m_estado.valido()
                               ? QString()
                               : QStringLiteral("Corrige los errores para guardar el turno."));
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
        refrescar();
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
        refrescar();
    }

    void eliminarEvento()
    {
        const int fila = m_tablaEventos->currentRow();
        if (fila < 0 || fila >= m_eventos.size())
            return;
        m_eventos.removeAt(fila);
        refrescar();
    }

    bool validar()
    {
        if (!m_estado.valido()) {
            QMessageBox::warning(
                this, QStringLiteral("Turno incompleto"),
                QStringLiteral("Corrige los errores señalados en la vista previa "
                               "antes de guardar."));
            return false;
        }
        m_turno = turnoDesdeFormulario();
        return true;
    }

    TurnoDTO m_turno;
    bool m_esNuevo = true;
    QStringList m_nombresExistentes;
    int m_duracionMinutos = 35;
    TurnoVisual::Estado m_estado;

    QLineEdit* m_nombre = nullptr;
    QTimeEdit* m_inicio = nullptr;
    QTimeEdit* m_fin = nullptr;
    QSpinBox* m_slots = nullptr;
    QTableWidget* m_tablaEventos = nullptr;
    QVector<EventoDTO> m_eventos;

    TurnoTimelineWidget* m_preview = nullptr;
    QFrame* m_estadoFrame = nullptr;
    QLabel* m_estadoTitulo = nullptr;
    QLabel* m_estadoResumen = nullptr;
    QLabel* m_estadoProblemas = nullptr;
    QDialogButtonBox* m_botones = nullptr;
};

} // namespace

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle("Configuración del Sistema");
    setMinimumSize(720, 620);
    resize(760, 660);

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
    m_spinDuracion->setObjectName(QStringLiteral("SettingsDurationSpin"));
    m_spinDuracion->setRange(30, 90);
    m_spinDuracion->setSuffix(" min");
    m_spinDuracion->setValue(35);

    auto *diasWidget = new QWidget(avanzadoTab);
    auto *diasLayout = new QVBoxLayout(diasWidget);
    diasLayout->setContentsMargins(0, 0, 0, 0);
    diasLayout->setSpacing(4);
    auto *diasTitulo = new QLabel("Días a planificar", diasWidget);
    diasTitulo->setStyleSheet("font-weight: 600;");
    diasLayout->addWidget(diasTitulo);
    const QStringList nombresDias = {QStringLiteral("Lunes"), QStringLiteral("Martes"),
                                     QStringLiteral("Miércoles"), QStringLiteral("Jueves"),
                                     QStringLiteral("Viernes"), QStringLiteral("Sábado")};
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
    form->addRow("Año máximo permitido", m_comboMaxAnios);
    form->addRow(diasWidget);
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
    btnDescartar->setAutoDefault(false);
    connect(btnDescartar, &QPushButton::clicked, this, &SettingsDialog::cancelarCambios);

    QPushButton *btnGuardar = new QPushButton("Guardar Configuración", this);
    btnGuardar->setObjectName(QStringLiteral("SettingsSaveButton"));
    btnGuardar->setStyleSheet("padding: 8px 16px; border: none; border-radius: 4px; background: #243c8a; color: white; font-weight: bold;");
    btnGuardar->setCursor(Qt::PointingHandCursor);
    btnGuardar->setDefault(true);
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

    m_tablaTurnos = new QTableWidget(0, 6, tab);
    m_tablaTurnos->setObjectName(QStringLiteral("TurnosTable"));
    m_tablaTurnos->setHorizontalHeaderLabels(
        {QStringLiteral("Turno"), QStringLiteral("Inicio"), QStringLiteral("Fin"),
         QStringLiteral("Franjas"), QStringLiteral("Eventos"),
         QStringLiteral("Estado")});
    m_tablaTurnos->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tablaTurnos->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tablaTurnos->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tablaTurnos->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tablaTurnos->horizontalHeader()->setSectionResizeMode(
        5, QHeaderView::ResizeToContents);
    m_tablaTurnos->verticalHeader()->setVisible(false);
    layout->addWidget(m_tablaTurnos, 1);

    m_resumenTurnos = new QLabel(tab);
    m_resumenTurnos->setObjectName(QStringLiteral("SettingsTurnosSummary"));
    m_resumenTurnos->setWordWrap(true);
    layout->addWidget(m_resumenTurnos);

    auto* botones = new QHBoxLayout();
    auto* btnAgregar = new QPushButton(QStringLiteral("Agregar turno"), tab);
    btnAgregar->setObjectName(QStringLiteral("SettingsAddTurnoButton"));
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
    connect(m_spinDuracion, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int) { recargarTablaTurnos(); });

    return tab;
}

void SettingsDialog::recargarTablaTurnos()
{
    if (!m_tablaTurnos)
        return;

    const ScheduleTheme::Palette pal = ScheduleTheme::current();
    int validos = 0;
    int avisos = 0;
    int errores = 0;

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

        const TurnoVisual::Estado estado =
            TurnoVisual::construir(turno, m_spinDuracion->value());

        QString icono;
        QString color;
        QString tooltip = QStringLiteral("Turno válido");
        switch (estado.severidad) {
        case TurnoVisual::Severidad::Ok:
            icono = QStringLiteral("✓");
            color = pal.success;
            ++validos;
            break;
        case TurnoVisual::Severidad::Aviso:
            icono = QStringLiteral("⚠");
            color = pal.warning;
            tooltip = QStringLiteral("Revisar");
            ++avisos;
            break;
        case TurnoVisual::Severidad::Error:
            icono = QStringLiteral("✕");
            color = pal.danger;
            tooltip = QStringLiteral("No se puede guardar");
            ++errores;
            break;
        }

        if (!estado.problemas.isEmpty()) {
            QStringList detalles;
            for (const TurnoVisual::Problema& problema : estado.problemas)
                detalles << QStringLiteral("• ") + problema.mensaje;
            tooltip = detalles.join(QStringLiteral("\n"));
        }

        auto* itemEstado = crear(icono);
        itemEstado->setForeground(QColor(color));
        QFont fuente = itemEstado->font();
        fuente.setBold(true);
        itemEstado->setFont(fuente);
        itemEstado->setToolTip(tooltip);
        m_tablaTurnos->setItem(fila, 5, itemEstado);
    }

    if (!m_resumenTurnos)
        return;

    if (m_turnos.isEmpty()) {
        m_resumenTurnos->setText(QStringLiteral("Sin turnos configurados."));
        m_resumenTurnos->setStyleSheet(
            QStringLiteral("color: %1; font-size: 12px;").arg(pal.textMuted));
        return;
    }

    m_resumenTurnos->setText(
        QStringLiteral("%1 válidos · %2 con avisos · %3 con errores")
            .arg(validos)
            .arg(avisos)
            .arg(errores));
    const QString colorResumen =
        errores > 0 ? pal.danger : (avisos > 0 ? pal.warning : pal.success);
    m_resumenTurnos->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
            .arg(colorResumen));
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
