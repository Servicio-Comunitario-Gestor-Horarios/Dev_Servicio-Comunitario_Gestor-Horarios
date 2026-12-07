#include "views/schedule_generation_widget.hpp"

#include <QLabel>
#include <QVBoxLayout>

#if defined(GESTOR_TIENE_BACKEND)

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLineEdit>
#include <QMessageBox>
#include <QPalette>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>

#include <middleware/internalclient.h>

#include "backend/database/comprobacion_validez.hpp"
#include "backend/services/CargadorConfiguracionSolver.hpp"
#include "backend/services/NucleoDatos.hpp"
#include "backend/services/ServicioAula.hpp"
#include "backend/services/ServicioCursos.hpp"
#include "backend/services/ServicioGeneracion.hpp"
#include "backend/services/ServicioMaterias.hpp"
#include "backend/services/ServicioPlanesEstudio.hpp"
#include "backend/services/ServicioProfesor.hpp"
#include "backend/services/ServicioTurnosEventos.hpp"
#include "backend/solver/config/solver_config.hpp"
#include "common/tipo_general.hpp"

#include "dialogs/gestion_cursos_dialog.hpp"
#include "dialogs/schedule_theme.hpp"
#include "frontend/preferencias_generacion.hpp"
#include "services/entrada_solver_builder.hpp"
#include "services/preferencias_docente_ui.hpp"
#include "services/puerto_solver_ipc.hpp"
#include "widgets/combo_multiple.hpp"
#include "widgets/selector_materias.hpp"

#include <algorithm>

namespace {

/// Alto de fila de las tablas: los controles de celda piden 32 px y el estilo
/// de ítem añade 4 px arriba y abajo; con las 30 px por defecto el control se
/// desbordaba por abajo y quedaba descentrado. Con 40 queda centrado.
constexpr int kAltoFilaControl = 40;

/// Crea una tarjeta con título y devuelve el layout vertical de su contenido.
QFrame* crearTarjeta(const QString& titulo, QVBoxLayout*& contenido, QWidget* padre)
{
    auto* tarjeta = new QFrame(padre);
    tarjeta->setObjectName(QStringLiteral("genCard"));
    auto* lay = new QVBoxLayout(tarjeta);
    lay->setContentsMargins(20, 18, 20, 20);
    lay->setSpacing(14);

    auto* encabezado = new QLabel(titulo, tarjeta);
    encabezado->setObjectName(QStringLiteral("genCardTitulo"));
    lay->addWidget(encabezado);

    contenido = new QVBoxLayout();
    contenido->setSpacing(12);
    lay->addLayout(contenido);
    return tarjeta;
}

QSpinBox* crearSpin(QWidget* padre, int minimo, int maximo, int valor, const QString& sufijo = {})
{
    auto* spin = new QSpinBox(padre);
    spin->setRange(minimo, maximo);
    spin->setValue(valor);
    if (!sufijo.isEmpty())
        spin->setSuffix(sufijo);
    return spin;
}

QComboBox* crearCombo(QWidget* padre, const QStringList& opciones, const QString& actual = {})
{
    auto* combo = new QComboBox(padre);
    combo->addItem(QString());
    combo->addItems(opciones);
    if (!actual.isEmpty()) {
        const int idx = combo->findText(actual);
        combo->setCurrentIndex(idx < 0 ? 0 : idx);
    }
    return combo;
}

QLabel* crearAyuda(const QString& texto, QWidget* padre)
{
    auto* ayuda = new QLabel(texto, padre);
    ayuda->setObjectName(QStringLiteral("genAyuda"));
    ayuda->setWordWrap(true);
    return ayuda;
}

/// Paleta de la ventana de generación. En oscuro usa el mismo fondo que el
/// tema global de la ventana principal para que la página no desentone (las
/// tarjetas conservan su superficie elevada).
ScheduleTheme::Palette paletaGeneracion()
{
    ScheduleTheme::Palette p = ScheduleTheme::current();
    if (p.dark)
        p.bg = QStringLiteral("#121212");
    return p;
}

/**
 * Estiliza un desplegable y, sobre todo, su lista emergente.
 *
 * El popup de un QComboBox es una ventana aparte: si solo se estiliza el combo
 * cerrado, la lista puede acabar usando la paleta del sistema (fondo oscuro con
 * texto oscuro en modo claro). Por eso se fija tanto la paleta como una hoja de
 * estilo propia de la vista, con colores concretos para ítem normal, hover y
 * seleccionado.
 */
void estilizarCombo(QComboBox* combo, const ScheduleTheme::Palette& p)
{
    if (!combo)
        return;

    combo->setStyleSheet(QStringLiteral(
        "QComboBox { background-color: %1; color: %2; border: 1px solid %3;"
        " border-radius: 8px; padding: 3px 8px; min-height: 24px; }"
        "QComboBox:focus { border-color: %5; }"
        "QComboBox::drop-down { border: none; width: 20px; }"
        "QComboBox QAbstractItemView { background-color: %4; color: %2;"
        " border: 1px solid %3; selection-background-color: %5;"
        " selection-color: #FFFFFF; outline: none; }"
        "QComboBox QAbstractItemView::item { background-color: %4; color: %2;"
        " padding: 4px 8px; min-height: 22px; }"
        "QComboBox QAbstractItemView::item:selected { background-color: %5;"
        " color: #FFFFFF; }")
        .arg(p.surface2, p.text, p.border, p.surface, p.accent));

    QAbstractItemView* vista = combo->view();
    if (!vista)
        return;

    const QColor fondo(p.surface);
    const QColor texto(p.text);
    const QColor resalte(p.accent);

    QPalette paleta = vista->palette();
    paleta.setColor(QPalette::Base, fondo);
    paleta.setColor(QPalette::Window, fondo);
    paleta.setColor(QPalette::Text, texto);
    paleta.setColor(QPalette::WindowText, texto);
    paleta.setColor(QPalette::ButtonText, texto);
    paleta.setColor(QPalette::Highlight, resalte);
    paleta.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
    vista->setPalette(paleta);
    vista->viewport()->setPalette(paleta);
    vista->setAutoFillBackground(true);

    vista->setStyleSheet(QStringLiteral(
        "QAbstractItemView { background-color: %1; color: %2; border: 1px solid %3;"
        " selection-background-color: %4; selection-color: #FFFFFF; outline: none; }"
        "QAbstractItemView::item { background-color: %1; color: %2;"
        " padding: 4px 8px; min-height: 22px; }"
        "QAbstractItemView::item:hover { background-color: %5; color: %2; }"
        "QAbstractItemView::item:selected { background-color: %4; color: #FFFFFF; }")
        .arg(p.surface, p.text, p.border, p.accent, p.surface3));
}

/// Aplica el estilo a todos los combos presentes (incluidos los de las tablas).
void estilizarCombos(QWidget* raiz, const ScheduleTheme::Palette& p)
{
    if (!raiz)
        return;
    for (QComboBox* combo : raiz->findChildren<QComboBox*>())
        estilizarCombo(combo, p);
}

} // namespace

ScheduleGenerationWidget::ScheduleGenerationWidget(QWidget* parent)
    : QWidget(parent)
{
    construirUi();
    recargarConfiguracionAvanzada();
    aplicarEstilo();
}

ScheduleGenerationWidget::~ScheduleGenerationWidget() = default;

void ScheduleGenerationWidget::setClient(InternalClient* client)
{
    m_client = client;
    if (!m_servicio) {
        m_puerto = new PuertoSolverIpc(client, this);
        // La huella incluye la duración efectiva (spec 011): si el dominio o D
        // cambian durante el cálculo, el resultado se marca «datos anteriores».
        m_servicio = new ServicioGeneracion(
            *m_puerto, 300000,
            [this]() {
                return m_nucleo ? GeneracionSolver::huellaActual(*m_nucleo, leerOpciones())
                                : QString();
            },
            {},
            [this]() {
                return m_nucleo ? m_nucleo->comprobarValidezBase().mensaje : QString();
            },
            this);
        connect(m_servicio, &ServicioGeneracion::finalizada,
                this, &ScheduleGenerationWidget::onGeneracionFinalizada);
    }
}

void ScheduleGenerationWidget::setNucleoDatos(NucleoDatos* nucleo)
{
    m_nucleo = nucleo;
    recargarDesdeNucleo();
}

void ScheduleGenerationWidget::setSchedulesDirectory(const QString& directorio)
{
    m_schedulesDir = directorio;
}

void ScheduleGenerationWidget::actualizarTema(bool /*modoOscuro*/)
{
    // El palet lo lee `ScheduleTheme::current()` del estado global de la app,
    // que la ventana ya actualizó antes de llamar aquí.
    aplicarEstilo();
}

void ScheduleGenerationWidget::recargarDesdeNucleo()
{
    poblarPlanes();
    poblarCatalogos();
    poblarCursos();
    poblarDocentes();

    // Días, aula fija y duración viven en Configuración → Avanzado; las franjas
    // por día se derivan de los turnos de la base.
    recargarConfiguracionAvanzada();

    // Los combos se crean al poblar: reaplicar el estilo deja sus popups con la
    // paleta del tema (si no, la del árbol deja los ítems sin fondo y en negro).
    aplicarEstilo();
}

void ScheduleGenerationWidget::refrescarCursos()
{
    poblarCatalogos();
    poblarCursos();

    // Actualizar las opciones de años de los docentes sin rehacer la tabla:
    // las horas, el turno y el plan ya elegidos se conservan.
    QStringList textosAnios;
    QVariantList datosAnios;
    for (int anio : m_aniosDisponibles) {
        textosAnios << QString::number(anio);
        datosAnios << anio;
    }

    for (int fila = 0; fila < m_tablaDocentes->rowCount(); ++fila) {
        auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5));
        if (!combo)
            continue;
        const QVariantList seleccion = combo->datosSeleccionados();
        combo->clear();
        combo->setTextoVacio(QStringLiteral("Todos"));
        combo->agregarOpciones(textosAnios, datosAnios);
        if (!seleccion.isEmpty())
            combo->setSeleccionDatos(seleccion);
    }

    estilizarCombos(this, paletaGeneracion());
}

void ScheduleGenerationWidget::recargarConfiguracionAvanzada()
{
    if (m_nucleo) {
        if (const auto turnos = m_nucleo->listarTurnos(); turnos.ok) {
            int total = 0;
            for (const TurnoDTO& turno : turnos.valor)
                total += qMax(0, turno.numSlots);
            m_slotsDia = total;
        }
    }

    const QSettings settings(QStringLiteral("LiceoRobertSerra"),
                             QStringLiteral("GestorHorarios"));
    m_numDias = PreferenciasGeneracion::dias();
    m_usarAulasFijas = settings.value(QStringLiteral("generacion/aulaFija"), true).toBool();

    actualizarResumenParametros();
    actualizarEstadoAulasFijas();
}

void ScheduleGenerationWidget::actualizarResumenParametros()
{
    if (!m_lblParametros)
        return;

    int duracion = 0;
    if (m_nucleo) {
        if (const auto config = m_nucleo->configuracionHoraria(); config.ok)
            duracion = config.valor.duracionMinutos;
    }

    QStringList partes;
    partes << QStringLiteral("%1 día%2").arg(m_numDias).arg(m_numDias == 1 ? QString() : QStringLiteral("s"));
    if (m_slotsDia > 0)
        partes << QStringLiteral("%1 franjas/día").arg(m_slotsDia);
    partes << (m_usarAulasFijas ? QStringLiteral("aula fija por curso")
                                : QStringLiteral("aulas asignadas por el motor"));
    if (duracion > 0)
        partes << QStringLiteral("%1 min por franja").arg(duracion);

    m_lblParametros->setText(
        QStringLiteral("Generación con: %1.").arg(partes.join(QStringLiteral(" · "))));
}

// ─────────────────────────────────────────────────────────────────────────
// Construcción de la interfaz
// ─────────────────────────────────────────────────────────────────────────

void ScheduleGenerationWidget::construirUi()
{
    setObjectName(QStringLiteral("genRoot"));
    // Un QWidget simple no pinta su `background` de QSS sin este atributo.
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(34, 28, 34, 22);
    root->setSpacing(16);

    auto* titulo = new QLabel(QStringLiteral("Generación de Horario"), this);
    titulo->setObjectName(QStringLiteral("genTitulo"));
    root->addWidget(titulo);

    auto* subtitulo = new QLabel(
        QStringLiteral("Configura los parámetros del motor y genera los horarios. "
                       "Los datos de docentes, aulas, materias y cursos se toman "
                       "de la base de datos."),
        this);
    subtitulo->setObjectName(QStringLiteral("genSubtitulo"));
    subtitulo->setWordWrap(true);
    root->addWidget(subtitulo);

    // ── Área desplazable con las tarjetas ─────────────────────────────────
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("genScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* contenedor = new QWidget(scroll);
    contenedor->setObjectName(QStringLiteral("genContenedor"));
    contenedor->setAttribute(Qt::WA_StyledBackground, true);
    auto* columna = new QVBoxLayout(contenedor);
    columna->setContentsMargins(2, 2, 12, 2);
    columna->setSpacing(16);

    // ── Tarjeta: parámetros generales ─────────────────────────────────────
    {
        QVBoxLayout* contenido = nullptr;
        QFrame* tarjeta = crearTarjeta(QStringLiteral("Parámetros generales"), contenido, contenedor);

        m_lblParametros = new QLabel(tarjeta);
        m_lblParametros->setObjectName(QStringLiteral("genParametros"));
        m_lblParametros->setWordWrap(true);
        contenido->addWidget(m_lblParametros);

        contenido->addWidget(crearAyuda(
            QStringLiteral("Los días a planificar, el aula fija y la duración de la hora "
                           "académica se configuran en «Configuración → Avanzado». Las "
                           "franjas por día se calculan sumando las de los turnos."),
            tarjeta));
        columna->addWidget(tarjeta);
    }

    // ── Tarjeta: cursos ───────────────────────────────────────────────────
    {
        QVBoxLayout* contenido = nullptr;
        QFrame* tarjeta = crearTarjeta(QStringLiteral("Cursos"), contenido, contenedor);

        contenido->addWidget(crearAyuda(
            QStringLiteral("Elige el turno, el plan de estudio, el número de estudiantes y el "
                           "aula fija de cada curso. El solver exige turno y plan; con aulas "
                           "fijas activas también exige un aula del tipo general. Los años y las "
                           "secciones se crean y eliminan con «Gestionar años y secciones»."),
            tarjeta));

        m_tablaCursos = new QTableWidget(tarjeta);
        m_tablaCursos->setObjectName(QStringLiteral("genTablaCursos"));
        m_tablaCursos->setColumnCount(5);
        m_tablaCursos->setHorizontalHeaderLabels(
            {QStringLiteral("Curso"), QStringLiteral("Turno"),
             QStringLiteral("Plan de estudio"), QStringLiteral("Nº estudiantes"),
             QStringLiteral("Aula fija")});
        m_tablaCursos->verticalHeader()->setVisible(false);
        m_tablaCursos->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_tablaCursos->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_tablaCursos->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_tablaCursos->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_tablaCursos->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
        m_tablaCursos->setSelectionMode(QAbstractItemView::NoSelection);
        m_tablaCursos->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tablaCursos->setMinimumHeight(180);
        m_tablaCursos->verticalHeader()->setDefaultSectionSize(kAltoFilaControl);
        contenido->addWidget(m_tablaCursos);

        m_lblAulasFijas = new QLabel(tarjeta);
        m_lblAulasFijas->setObjectName(QStringLiteral("genAulasFijasEstado"));
        m_lblAulasFijas->setWordWrap(true);
        contenido->addWidget(m_lblAulasFijas);

        auto* botones = new QHBoxLayout();
        auto* btnGestionar = new QPushButton(QStringLiteral("Gestionar años y secciones…"), tarjeta);
        btnGestionar->setCursor(Qt::PointingHandCursor);
        connect(btnGestionar, &QPushButton::clicked, this, [this]() {
            if (!m_nucleo)
                return;
            GestionCursosDialog dialog(m_nucleo, this);
            connect(&dialog, &GestionCursosDialog::cursosCambiados,
                    this, &ScheduleGenerationWidget::refrescarCursos);
            dialog.exec();
        });
        botones->addWidget(btnGestionar);

        auto* btnCompletarAulas = new QPushButton(QStringLiteral("Completar aulas fijas"), tarjeta);
        btnCompletarAulas->setCursor(Qt::PointingHandCursor);
        connect(btnCompletarAulas, &QPushButton::clicked, this, [this]() {
            completarAulasFijas(false);
        });
        botones->addWidget(btnCompletarAulas);

        auto* btnRecargar = new QPushButton(QStringLiteral("Recargar desde la base"), tarjeta);
        btnRecargar->setCursor(Qt::PointingHandCursor);
        connect(btnRecargar, &QPushButton::clicked, this, &ScheduleGenerationWidget::recargarDesdeNucleo);
        botones->addWidget(btnRecargar);
        botones->addStretch(1);
        contenido->addLayout(botones);

        columna->addWidget(tarjeta);
    }

    // ── Tarjeta: docentes ─────────────────────────────────────────────────
    {
        QVBoxLayout* contenido = nullptr;
        QFrame* tarjeta = crearTarjeta(QStringLiteral("Docentes"), contenido, contenedor);

        contenido->addWidget(crearAyuda(
            QStringLiteral("Ajusta las horas semanales y, si quieres, el turno, el plan "
                           "y los años preferidos del docente."),
            tarjeta));

        m_tablaDocentes = new QTableWidget(tarjeta);
        m_tablaDocentes->setObjectName(QStringLiteral("genTablaDocentes"));
        m_tablaDocentes->setColumnCount(6);
        m_tablaDocentes->setHorizontalHeaderLabels(
            {QStringLiteral("Docente"), QStringLiteral("Horas requeridas"),
             QStringLiteral("Horas en aula"), QStringLiteral("Turno"),
             QStringLiteral("Plan"), QStringLiteral("Años")});
        m_tablaDocentes->verticalHeader()->setVisible(false);
        m_tablaDocentes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_tablaDocentes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_tablaDocentes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_tablaDocentes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_tablaDocentes->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
        m_tablaDocentes->setSelectionMode(QAbstractItemView::NoSelection);
        m_tablaDocentes->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tablaDocentes->setMinimumHeight(200);
        m_tablaDocentes->verticalHeader()->setDefaultSectionSize(kAltoFilaControl);
        // La columna de años es interactiva: su desplegable no declara el ancho
        // del resumen que dibuja, así que se fija un ancho legible.
        m_tablaDocentes->setColumnWidth(5, 140);
        contenido->addWidget(m_tablaDocentes);

        auto* botones = new QHBoxLayout();
        m_btnSugerirHoras = new QPushButton(
            QStringLiteral("Recalcular horas sugeridas por docente"), tarjeta);
        m_btnSugerirHoras->setCursor(Qt::PointingHandCursor);
        connect(m_btnSugerirHoras, &QPushButton::clicked, this, [this]() {
            if (!m_nucleo)
                return;
            const GeneracionSolver::OpcionesUI opciones = leerOpciones();
            const QMap<QString, int> sugeridas =
                GeneracionSolver::horasSugeridasPorDocente(*m_nucleo, opciones.cursos);
            for (int fila = 0; fila < m_docentesNombres.size(); ++fila) {
                const int valor = sugeridas.value(m_docentesNombres[fila], 0);
                if (valor <= 0)
                    continue;
                if (auto* req = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 1)))
                    req->setValue(valor);
                if (auto* aula = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 2)))
                    aula->setValue(valor);
            }
            establecerEstado(QStringLiteral("Horas sugeridas recalculadas."));
        });
        botones->addWidget(m_btnSugerirHoras);
        botones->addStretch(1);
        contenido->addLayout(botones);

        columna->addWidget(tarjeta);
    }

    // ── Tarjeta: presets ──────────────────────────────────────────────────
    {
        QVBoxLayout* contenido = nullptr;
        QFrame* tarjeta = crearTarjeta(QStringLiteral("Presets"), contenido, contenedor);

        contenido->addWidget(crearAyuda(
            QStringLiteral("Los presets usan el mismo formato que la configuración del "
                           "motor, de modo que se pueden reutilizar o inspeccionar."),
            tarjeta));

        auto* botones = new QHBoxLayout();
        m_btnCargarPreset = new QPushButton(QStringLiteral("Cargar preset…"), tarjeta);
        m_btnGuardarPreset = new QPushButton(QStringLiteral("Guardar preset…"), tarjeta);
        for (auto* b : {m_btnCargarPreset, m_btnGuardarPreset})
            b->setCursor(Qt::PointingHandCursor);
        connect(m_btnCargarPreset, &QPushButton::clicked, this, &ScheduleGenerationWidget::onCargarPreset);
        connect(m_btnGuardarPreset, &QPushButton::clicked, this, &ScheduleGenerationWidget::onGuardarPreset);
        botones->addWidget(m_btnCargarPreset);
        botones->addWidget(m_btnGuardarPreset);
        botones->addStretch(1);
        contenido->addLayout(botones);

        columna->addWidget(tarjeta);
    }

    columna->addStretch(1);
    scroll->setWidget(contenedor);
    root->addWidget(scroll, 1);

    // ── Barra inferior: estado + acción ───────────────────────────────────
    auto* barra = new QHBoxLayout();
    barra->setSpacing(14);

    m_lblEstado = new QLabel(QStringLiteral("Listo para generar."), this);
    m_lblEstado->setObjectName(QStringLiteral("genEstado"));

    m_progreso = new QProgressBar(this);
    m_progreso->setRange(0, 0); // indeterminado
    m_progreso->setFixedWidth(160);
    m_progreso->setVisible(false);

    m_btnGenerar = new QPushButton(QStringLiteral("Generar horarios"), this);
    m_btnGenerar->setObjectName(QStringLiteral("genBotonGenerar"));
    m_btnGenerar->setCursor(Qt::PointingHandCursor);
    m_btnGenerar->setMinimumHeight(40);
    m_btnGenerar->setMinimumWidth(190);
    connect(m_btnGenerar, &QPushButton::clicked, this, &ScheduleGenerationWidget::onGenerarClicked);

    barra->addWidget(m_lblEstado);
    barra->addStretch(1);
    barra->addWidget(m_progreso);
    barra->addWidget(m_btnGenerar);
    root->addLayout(barra);
}

void ScheduleGenerationWidget::aplicarEstilo()
{
    const ScheduleTheme::Palette p = paletaGeneracion();

    QString qss = QStringLiteral(R"QSS(
QWidget#genRoot, QWidget#genContenedor { background: %BG%; }
QLabel#genTitulo { font-size: 26px; font-weight: 800; color: %TEXT%; }
QLabel#genSubtitulo { font-size: 13px; color: %MUTED%; }
QLabel#genAyuda { font-size: 12px; color: %MUTED%; }
QLabel#genCardTitulo { font-size: 15px; font-weight: 700; color: %TEXT%; }
QLabel { color: %TEXT%; }
QFrame#genCard { background: %SURFACE%; border: 1px solid %BORDER%; border-radius: 14px; }
QScrollArea#genScroll { background: transparent; border: none; }
QTableWidget { background: %SURFACE%; color: %TEXT%; border: 1px solid %BORDER%;
  border-radius: 10px; gridline-color: %BORDER_STRONG%; }
QTableWidget::item { padding: 4px 6px; }
QHeaderView::section { background: %SURFACE2%; color: %MUTED%; border: none;
  border-bottom: 1px solid %BORDER_STRONG%; padding: 6px 8px; font-weight: 600; }
QComboBox, QSpinBox, QLineEdit { background: %SURFACE2%; color: %TEXT%;
  border: 1px solid %BORDER%; border-radius: 8px; padding: 3px 8px; min-height: 24px; }
QComboBox QAbstractItemView { background-color: %SURFACE%; color: %TEXT%;
  border: 1px solid %BORDER%; selection-background-color: %ACCENT%;
  selection-color: #FFFFFF; outline: none; }
QComboBox QAbstractItemView::item { background-color: %SURFACE%; color: %TEXT%;
  padding: 4px 8px; min-height: 22px; }
QComboBox QAbstractItemView::item:selected { background-color: %ACCENT%;
  color: #FFFFFF; }
QCheckBox { color: %TEXT%; }
QPushButton { background: %SURFACE2%; color: %TEXT%; border: 1px solid %BORDER%;
  border-radius: 8px; padding: 6px 14px; }
QPushButton:hover { border-color: %ACCENT%; }
QPushButton#genBotonGenerar { background: %ACCENT%; color: #FFFFFF; border: none;
  border-radius: 10px; font-size: 14px; font-weight: 700; padding: 8px 22px; }
QPushButton#genBotonGenerar:hover { background: %ACCENT_STRONG%; }
QPushButton#genBotonGenerar:disabled { background: %SURFACE3%; color: %SUBTLE%; }
QProgressBar { background: %SURFACE2%; border: 1px solid %BORDER%; border-radius: 6px;
  text-align: center; color: %TEXT%; }
QProgressBar::chunk { background: %ACCENT%; border-radius: 5px; }
QScrollBar:vertical { background: transparent; width: 10px; }
QScrollBar::handle:vertical { background: %BORDER_STRONG%; border-radius: 5px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
)QSS");

    qss.replace(QStringLiteral("%BG%"), p.bg);
    qss.replace(QStringLiteral("%SURFACE3%"), p.surface3);
    qss.replace(QStringLiteral("%SURFACE2%"), p.surface2);
    qss.replace(QStringLiteral("%SURFACE%"), p.surface);
    qss.replace(QStringLiteral("%BORDER_STRONG%"), p.borderStrong);
    qss.replace(QStringLiteral("%BORDER%"), p.border);
    qss.replace(QStringLiteral("%ACCENT_STRONG%"), p.accentStrong);
    qss.replace(QStringLiteral("%ACCENT%"), p.accent);
    qss.replace(QStringLiteral("%TEXT%"), p.text);
    qss.replace(QStringLiteral("%MUTED%"), p.textMuted);
    qss.replace(QStringLiteral("%SUBTLE%"), p.textSubtle);

    // El estado se colorea aparte para poder marcar errores.
    if (m_estadoError)
        qss += QStringLiteral("QLabel#genEstado { color: %1; font-size: 12px; }").arg(p.danger);
    else
        qss += QStringLiteral("QLabel#genEstado { color: %1; font-size: 12px; }").arg(p.textMuted);

    setStyleSheet(qss);

    // Los popups de los QComboBox son ventanas aparte y no siempre heredan la
    // hoja de estilo del contenedor. Se les fija paleta y estilo propios para
    // que en modo claro se vean blancos con texto oscuro y en oscuro al revés.
    estilizarCombos(this, p);
}

// ─────────────────────────────────────────────────────────────────────────
// Poblado de datos
// ─────────────────────────────────────────────────────────────────────────

void ScheduleGenerationWidget::poblarPlanes()
{
    m_planesCodigos.clear();
    if (!m_nucleo)
        return;
    if (const auto r = m_nucleo->listarPlanes(); r.ok) {
        for (const PlanDTO& plan : r.valor)
            m_planesCodigos << plan.codigo;
    }
}

void ScheduleGenerationWidget::poblarCatalogos()
{
    m_aniosDisponibles.clear();
    m_materiasDisponibles.clear();
    if (!m_nucleo)
        return;

    if (const auto cursos = m_nucleo->listarCursos(); cursos.ok) {
        for (const CursoDTO& curso : cursos.valor)
            if (!m_aniosDisponibles.contains(curso.anio))
                m_aniosDisponibles.append(curso.anio);
        std::sort(m_aniosDisponibles.begin(), m_aniosDisponibles.end());
    }

    if (const auto materias = m_nucleo->listarMaterias(); materias.ok) {
        for (const MateriaDTO& materia : materias.valor)
            m_materiasDisponibles << materia.nombre;
    }
}

void ScheduleGenerationWidget::poblarCursos()
{
    m_cursosNombres.clear();
    m_cursosIds.clear();
    m_cursosDatos.clear();
    m_turnosNombres.clear();
    if (!m_tablaCursos)
        return;
    m_tablaCursos->setRowCount(0);
    if (!m_nucleo)
        return;

    if (const auto t = m_nucleo->listarTurnos(); t.ok) {
        for (const TurnoDTO& turno : t.valor)
            m_turnosNombres << turno.nombre;
    }

    QVector<AulaDTO> aulasGenerales;
    if (const auto aulas = m_nucleo->listarAulas(); aulas.ok) {
        for (const AulaDTO& aula : aulas.valor) {
            if (ServicioTiposAula::claveTipo(aula.tipoAula) == tipo_general::clave())
                aulasGenerales.append(aula);
        }
    }
    std::sort(aulasGenerales.begin(), aulasGenerales.end(),
              [](const AulaDTO& a, const AulaDTO& b) { return nombreAntes(a.nombre, b.nombre); });

    const auto r = m_nucleo->listarCursos();
    if (!r.ok)
        return;

    const QVector<CursoDTO>& cursos = r.valor;
    m_tablaCursos->setRowCount(cursos.size());
    for (int fila = 0; fila < cursos.size(); ++fila) {
        const CursoDTO& curso = cursos[fila];
        const QString nombre = nombreCurso(curso.anio, curso.seccion);
        m_cursosNombres << nombre;
        m_cursosIds << curso.id;
        m_cursosDatos << curso;

        auto* itemNombre = new QTableWidgetItem(nombre);
        itemNombre->setFlags(itemNombre->flags() & ~Qt::ItemIsEditable);
        m_tablaCursos->setItem(fila, 0, itemNombre);

        // Turno: el solver exige que cada curso declare uno (V7). Se persiste en
        // `Cursos.turno` para que la autoasignación de aulas use el mismo dato.
        auto* comboTurno = new QComboBox(m_tablaCursos);
        comboTurno->addItem(QStringLiteral("— Sin turno —"));
        comboTurno->addItems(m_turnosNombres);
        if (!curso.turno.isEmpty()) {
            const int idx = comboTurno->findText(curso.turno);
            if (idx >= 0)
                comboTurno->setCurrentIndex(idx);
        }
        m_tablaCursos->setCellWidget(fila, 1, comboTurno);

        m_tablaCursos->setCellWidget(fila, 2, crearCombo(m_tablaCursos, m_planesCodigos));

        auto* spin = crearSpin(m_tablaCursos, 1, 500, 30);
        m_tablaCursos->setCellWidget(fila, 3, spin);

        auto* comboAula = new QComboBox(m_tablaCursos);
        comboAula->addItem(QStringLiteral("— Sin aula —"), -1);
        for (const AulaDTO& aula : aulasGenerales)
            comboAula->addItem(aula.nombre, aula.id);
        const int indiceAula = curso.aula > 0 ? comboAula->findData(curso.aula) : 0;
        comboAula->setCurrentIndex(indiceAula >= 0 ? indiceAula : 0);
        m_tablaCursos->setCellWidget(fila, 4, comboAula);

        connect(comboTurno, &QComboBox::currentIndexChanged, this,
                [this, fila]() { guardarCursoDeFila(fila); });
        connect(comboAula, &QComboBox::currentIndexChanged, this,
                [this, fila]() { guardarCursoDeFila(fila); });
    }

    actualizarEstadoAulasFijas();

    // Los combos se acaban de crear: aplicarles ya el tema evita que su lista
    // emergente quede con la paleta del sistema.
    estilizarCombos(this, paletaGeneracion());
}

void ScheduleGenerationWidget::guardarCursoDeFila(int fila)
{
    if (!m_nucleo || fila < 0 || fila >= m_cursosIds.size()
        || fila >= m_cursosDatos.size())
        return;

    const CursoDTO& curso = m_cursosDatos[fila];
    QString turno;
    if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 1))) {
        if (combo->currentIndex() > 0)
            turno = combo->currentText().trimmed();
    }

    int aula = -1;
    if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 4)))
        aula = combo->currentData().toInt();

    const auto resultado =
        m_nucleo->actualizarCurso(m_cursosIds[fila], curso.anio, curso.seccion, turno, aula);
    if (!resultado.ok) {
        establecerEstado(
            QStringLiteral("No se pudo guardar el curso %1: %2")
                .arg(nombreCurso(curso.anio, curso.seccion), resultado.mensajeError),
            true);
        return;
    }

    m_cursosDatos[fila] = resultado.valor;
    actualizarEstadoAulasFijas();
}

void ScheduleGenerationWidget::actualizarEstadoAulasFijas()
{
    if (!m_lblAulasFijas)
        return;

    if (!m_usarAulasFijas) {
        m_lblAulasFijas->setText(
            QStringLiteral("Modo de aulas móviles: el aula fija de cada curso se ignora."));
        return;
    }

    int sinAula = 0;
    if (m_tablaCursos) {
        for (int fila = 0; fila < m_tablaCursos->rowCount(); ++fila) {
            auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 4));
            if (!combo || combo->currentData().toInt() <= 0)
                ++sinAula;
        }
    }

    m_lblAulasFijas->setText(
        sinAula == 0
            ? QStringLiteral("Aulas fijas activas: todos los cursos tienen aula asignada.")
            : QStringLiteral("Aulas fijas activas · %1 curso%2 sin aula. "
                             "Puedes asignarlas a mano o pulsar «Completar aulas fijas».")
                  .arg(sinAula)
                  .arg(sinAula == 1 ? QString() : QStringLiteral("s")));
}

void ScheduleGenerationWidget::sincronizarAulasDesdeNucleo()
{
    if (!m_nucleo || !m_tablaCursos)
        return;

    const auto cursos = m_nucleo->listarCursos();
    if (!cursos.ok)
        return;

    for (const CursoDTO& curso : cursos.valor) {
        const int fila = m_cursosIds.indexOf(curso.id);
        if (fila < 0 || fila >= m_cursosDatos.size())
            continue;
        m_cursosDatos[fila] = curso;
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 4))) {
            const QSignalBlocker blocker(combo);
            const int indice = combo->findData(curso.aula);
            combo->setCurrentIndex(indice >= 0 ? indice : 0);
        }
    }
    actualizarEstadoAulasFijas();
}

bool ScheduleGenerationWidget::completarAulasFijas(bool silencioso)
{
    if (!m_nucleo || !m_usarAulasFijas)
        return true;

    const auto resultado = m_nucleo->asignarAulasFijasPendientes();
    if (!resultado.ok) {
        QMessageBox::warning(this, QStringLiteral("No se pudieron asignar las aulas"),
                             resultado.mensajeError);
        return false;
    }

    if (resultado.valor.asignadas > 0)
        sincronizarAulasDesdeNucleo();

    QStringList problemas;
    if (!resultado.valor.cursosSinTurno.isEmpty()) {
        problemas << QStringLiteral("Sin turno (asígnalo primero): %1")
                         .arg(resultado.valor.cursosSinTurno.join(QStringLiteral(", ")));
    }
    if (!resultado.valor.cursosSinAula.isEmpty()) {
        problemas << QStringLiteral("Sin aula general libre en su turno: %1")
                         .arg(resultado.valor.cursosSinAula.join(QStringLiteral(", ")));
    }

    if (!problemas.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Faltan aulas fijas"),
            QStringLiteral("No se pudieron asignar todas las aulas fijas.\n\n%1")
                .arg(problemas.join(QStringLiteral("\n\n"))));
        return false;
    }

    if (!silencioso) {
        QMessageBox::information(
            this, QStringLiteral("Aulas fijas"),
            resultado.valor.asignadas > 0
                ? QStringLiteral("Se asignaron %1 aulas fijas.")
                      .arg(resultado.valor.asignadas)
                : QStringLiteral("Todos los cursos ya tenían aula fija."));
    }
    return true;
}

void ScheduleGenerationWidget::poblarDocentes()
{
    m_docentesNombres.clear();
    m_docentesIds.clear();
    m_docentesAjustados.clear();
    if (!m_tablaDocentes)
        return;
    m_tablaDocentes->setRowCount(0);
    if (!m_nucleo)
        return;

    const auto r = m_nucleo->listarDocentes();
    if (!r.ok)
        return;

    QStringList turnos;
    if (const auto t = m_nucleo->listarTurnos(); t.ok) {
        for (const TurnoDTO& turno : t.valor)
            turnos << turno.nombre;
    }

    // Opciones del desplegable de años (el dato guardado es el número de año).
    QStringList textosAnios;
    QVariantList datosAnios;
    for (int anio : m_aniosDisponibles) {
        textosAnios << QString::number(anio);
        datosAnios << anio;
    }

    const QVector<ProfesorDTO>& docentes = r.valor;
    m_tablaDocentes->setRowCount(docentes.size());
    for (int fila = 0; fila < docentes.size(); ++fila) {
        const ProfesorDTO& docente = docentes[fila];
        m_docentesNombres << docente.nombre;
        m_docentesIds << docente.id;

        // Preferencias capturadas en el formulario del docente (opcionales).
        // Un preset cargado después las sobrescribe con sus propios valores.
        const PreferenciasDocenteUI::Preferencia preferencia =
            PreferenciasDocenteUI::leer(docente.id);

        auto* itemNombre = new QTableWidgetItem(docente.nombre);
        itemNombre->setFlags(itemNombre->flags() & ~Qt::ItemIsEditable);
        m_tablaDocentes->setItem(fila, 0, itemNombre);

        // Tope semanal por defecto del centro: 36 horas requeridas y 36 en aula.
        constexpr int kHorasPorDefecto = 36;
        m_tablaDocentes->setCellWidget(
            fila, 1, crearSpin(m_tablaDocentes, 1, 80, kHorasPorDefecto));
        m_tablaDocentes->setCellWidget(
            fila, 2, crearSpin(m_tablaDocentes, 1, 80, kHorasPorDefecto));

        auto* comboTurno = crearCombo(m_tablaDocentes, turnos, preferencia.turno);
        m_tablaDocentes->setCellWidget(fila, 3, comboTurno);
        auto* comboPlan = crearCombo(m_tablaDocentes, m_planesCodigos, preferencia.plan);
        m_tablaDocentes->setCellWidget(fila, 4, comboPlan);

        auto* comboAnios = new ComboMultiple(m_tablaDocentes);
        comboAnios->setTextoVacio(QStringLiteral("Todos"));
        comboAnios->agregarOpciones(textosAnios, datosAnios);
        if (preferencia.anio > 0)
            comboAnios->setSeleccionDatos(QVariantList{preferencia.anio});
        m_tablaDocentes->setCellWidget(fila, 5, comboAnios);

        // Un cambio manual en la fila la marca para no pisarla con las
        // preferencias del formulario en la próxima sincronización.
        const QString idDocente = docente.id;
        connect(comboTurno, &QComboBox::currentIndexChanged, this,
                [this, idDocente]() { m_docentesAjustados.insert(idDocente); });
        connect(comboPlan, &QComboBox::currentIndexChanged, this,
                [this, idDocente]() { m_docentesAjustados.insert(idDocente); });
        connect(comboAnios, &ComboMultiple::seleccionCambiada, this,
                [this, idDocente]() { m_docentesAjustados.insert(idDocente); });
    }

    // Igual que en cursos: los combos recién creados necesitan el estilo del
    // popup antes de que el usuario los abra.
    estilizarCombos(this, paletaGeneracion());
}

void ScheduleGenerationWidget::sincronizarDocentes()
{
    if (!m_nucleo || !m_tablaDocentes)
        return;

    const auto resultado = m_nucleo->listarDocentes();
    if (!resultado.ok)
        return;

    QStringList ids;
    for (const ProfesorDTO& docente : resultado.valor)
        ids << docente.id;

    if (ids != m_docentesIds) {
        // Conservar lo elegido para los docentes que siguen en la base.
        QMap<QString, GeneracionSolver::ParametrosDocente> valores;
        const int filas = qMin(m_docentesIds.size(), m_tablaDocentes->rowCount());
        for (int fila = 0; fila < filas; ++fila) {
            GeneracionSolver::ParametrosDocente pd;
            if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 1)))
                pd.horasRequeridas = spin->value();
            if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 2)))
                pd.horasAula = spin->value();
            if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 3)))
                pd.turno = combo->currentText().trimmed();
            if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 4)))
                pd.plan = combo->currentText().trimmed();
            if (auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5))) {
                for (const QVariant& dato : combo->datosSeleccionados()) {
                    const int anio = dato.toInt();
                    if (anio > 0)
                        pd.anios.append(anio);
                }
            }
            valores.insert(m_docentesIds[fila], pd);
        }

        poblarDocentes();

        for (int fila = 0; fila < m_docentesIds.size() && fila < m_tablaDocentes->rowCount();
             ++fila) {
            const auto it = valores.constFind(m_docentesIds[fila]);
            if (it == valores.constEnd())
                continue;   // docente nuevo: se queda con sus preferencias por defecto

            if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 1)))
                spin->setValue(it->horasRequeridas);
            if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 2)))
                spin->setValue(it->horasAula);
            if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 3))) {
                const int indice = combo->findText(it->turno);
                combo->setCurrentIndex(indice < 0 ? 0 : indice);
            }
            if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 4))) {
                const int indice = combo->findText(it->plan);
                combo->setCurrentIndex(indice < 0 ? 0 : indice);
            }
            if (auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5))) {
                QVariantList anios;
                for (int anio : it->anios)
                    anios << anio;
                combo->setSeleccionDatos(anios);
            }
            // Si la fila ya tenía valores propios, se respeta ante futuras
            // actualizaciones de las preferencias del formulario.
            if (!it->turno.isEmpty() || !it->plan.isEmpty() || !it->anios.isEmpty())
                m_docentesAjustados.insert(m_docentesIds[fila]);
        }
    }

    // Las filas sin valores propios se completan con lo guardado en el
    // formulario del docente (aunque el conjunto de docentes no haya cambiado).
    aplicarPreferenciasDocentes();
}

void ScheduleGenerationWidget::aplicarPreferenciasDocentes()
{
    if (!m_nucleo || !m_tablaDocentes)
        return;

    for (int fila = 0; fila < m_docentesIds.size() && fila < m_tablaDocentes->rowCount();
         ++fila) {
        const QString id = m_docentesIds[fila];
        if (m_docentesAjustados.contains(id))
            continue;   // el usuario (o un preset) ya fijó esta fila

        const PreferenciasDocenteUI::Preferencia preferencia =
            PreferenciasDocenteUI::leer(id);

        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 3))) {
            const QSignalBlocker blocker(combo);
            const int indice = preferencia.turno.isEmpty()
                                   ? 0
                                   : combo->findText(preferencia.turno);
            combo->setCurrentIndex(indice < 0 ? 0 : indice);
        }
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 4))) {
            const QSignalBlocker blocker(combo);
            const int indice = preferencia.plan.isEmpty()
                                   ? 0
                                   : combo->findText(preferencia.plan);
            combo->setCurrentIndex(indice < 0 ? 0 : indice);
        }
        if (auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5))) {
            const QSignalBlocker blocker(combo);
            combo->setSeleccionDatos(preferencia.anio > 0
                                         ? QVariantList{preferencia.anio}
                                         : QVariantList{});
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────
// Lectura / aplicación de opciones
// ─────────────────────────────────────────────────────────────────────────

GeneracionSolver::OpcionesUI ScheduleGenerationWidget::leerOpciones() const
{
    GeneracionSolver::OpcionesUI opciones;
    // Días, franjas por día y aula fija vienen de Configuración → Avanzado y de
    // los turnos de la base; el preset puede haberlos ajustado al cargarse.
    opciones.numDias = m_numDias;
    opciones.numSlotsDia = m_slotsDia;
    opciones.usarAulasFijas = m_usarAulasFijas;

    for (int fila = 0; fila < m_cursosNombres.size(); ++fila) {
        GeneracionSolver::ParametrosCurso pc;
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 1)))
            if (combo->currentIndex() > 0)
                pc.turno = combo->currentText().trimmed();
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 2)))
            pc.plan = combo->currentText().trimmed();
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaCursos->cellWidget(fila, 3)))
            pc.numEstudiantes = spin->value();
        opciones.cursos.insert(m_cursosNombres[fila], pc);
    }

    for (int fila = 0; fila < m_docentesNombres.size(); ++fila) {
        GeneracionSolver::ParametrosDocente pd;
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 1)))
            pd.horasRequeridas = spin->value();
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 2)))
            pd.horasAula = spin->value();
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 3)))
            pd.turno = combo->currentText().trimmed();
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 4)))
            pd.plan = combo->currentText().trimmed();
        if (auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5))) {
            for (const QVariant& dato : combo->datosSeleccionados()) {
                const int anio = dato.toInt();
                if (anio > 0 && !pd.anios.contains(anio))
                    pd.anios.append(anio);
            }
        }
        opciones.docentes.insert(m_docentesNombres[fila], pd);
    }

    return opciones;
}

void ScheduleGenerationWidget::aplicarOpciones(const GeneracionSolver::OpcionesUI& opciones)
{
    // La duración es global y se lee del núcleo; los días y el aula fija sí
    // pueden venir en el preset que se cargue.
    m_numDias = PreferenciasGeneracion::normalizarDias(opciones.numDias);
    m_usarAulasFijas = opciones.usarAulasFijas;
    if (opciones.numSlotsDia > 0 && m_slotsDia <= 0)
        m_slotsDia = opciones.numSlotsDia;
    actualizarResumenParametros();
    actualizarEstadoAulasFijas();

    for (int fila = 0; fila < m_cursosNombres.size(); ++fila) {
        const GeneracionSolver::ParametrosCurso pc =
            opciones.cursos.value(m_cursosNombres[fila]);
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 1))) {
            const int idx = combo->findText(pc.turno);
            combo->setCurrentIndex(idx < 0 ? 0 : idx);
        }
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaCursos->cellWidget(fila, 2))) {
            const int idx = combo->findText(pc.plan);
            combo->setCurrentIndex(idx < 0 ? 0 : idx);
        }
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaCursos->cellWidget(fila, 3)))
            spin->setValue(pc.numEstudiantes > 0 ? pc.numEstudiantes : 30);
    }

    for (int fila = 0; fila < m_docentesNombres.size(); ++fila) {
        const GeneracionSolver::ParametrosDocente pd =
            opciones.docentes.value(m_docentesNombres[fila]);
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 1)))
            if (pd.horasRequeridas > 0) spin->setValue(pd.horasRequeridas);
        if (auto* spin = qobject_cast<QSpinBox*>(m_tablaDocentes->cellWidget(fila, 2)))
            if (pd.horasAula > 0) spin->setValue(pd.horasAula);
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 3))) {
            const int idx = combo->findText(pd.turno);
            if (idx >= 0) combo->setCurrentIndex(idx);
        }
        if (auto* combo = qobject_cast<QComboBox*>(m_tablaDocentes->cellWidget(fila, 4))) {
            const int idx = combo->findText(pd.plan);
            if (idx >= 0) combo->setCurrentIndex(idx);
        }
        if (auto* combo = qobject_cast<ComboMultiple*>(m_tablaDocentes->cellWidget(fila, 5))) {
            QVariantList anios;
            for (int anio : pd.anios)
                anios << anio;
            combo->setSeleccionDatos(anios);
        }
        // El preset manda sobre las preferencias del formulario.
        if (opciones.docentes.contains(m_docentesNombres[fila]))
            m_docentesAjustados.insert(m_docentesIds.value(fila));
    }
}

// ─────────────────────────────────────────────────────────────────────────
// Generación
// ─────────────────────────────────────────────────────────────────────────

void ScheduleGenerationWidget::establecerEstado(const QString& texto, bool error)
{
    if (!m_lblEstado)
        return;
    m_estadoError = error;
    m_lblEstado->setText(texto);
    aplicarEstilo();
}

bool ScheduleGenerationWidget::validarConfiguracion(const GeneracionSolver::OpcionesUI& opciones,
                                                    QString& error) const
{
    if (!m_nucleo) {
        error = QStringLiteral("No hay conexión con la base de datos.");
        return false;
    }
    if (opciones.cursos.isEmpty()) {
        error = QStringLiteral("No hay cursos para planificar.");
        return false;
    }

    for (auto it = opciones.cursos.constBegin(); it != opciones.cursos.constEnd(); ++it) {
        if (it.value().turno.isEmpty()) {
            error = QStringLiteral("El curso «%1» no tiene un turno asignado.").arg(it.key());
            return false;
        }
        if (it.value().plan.isEmpty()) {
            error = QStringLiteral("El curso «%1» no tiene un plan de estudio asignado.")
                        .arg(it.key());
            return false;
        }
        if (it.value().numEstudiantes <= 0) {
            error = QStringLiteral("El curso «%1» debe tener más de 0 estudiantes.")
                        .arg(it.key());
            return false;
        }
    }
    return true;
}

void ScheduleGenerationWidget::onGenerarClicked()
{
    if (!m_servicio) {
        establecerEstado(QStringLiteral("El generador no está disponible."), true);
        return;
    }
    if (m_servicio->enCurso())
        return;

    // Validez de la base antes de componer (016 RF-1): sin esto, un catálogo roto se
    // manifestaría como «el aula no tiene tipo» y taparía la causa real.
    if (m_nucleo) {
        const validez_base::Comprobacion base = m_nucleo->comprobarValidezBase();
        if (!base.valida()) {
            establecerEstado(base.mensaje, true);
            ScheduleTheme::showStyledMessage(
                this, QStringLiteral("La base de datos no es válida"), base.mensaje, true);
            return;
        }
    }

#if defined(GESTOR_SOLVER_REQUIERE_RELEASE)
    // Build Debug de MSVC con OR-Tools en release: resolver corrompe el heap del
    // proceso de cálculo (0xC0000374). Se evita el envío y se explica la salida
    // (CMake define esta macro solo en esa combinación; ver CMakeLists raíz).
    const QString avisoRelease = QStringLiteral(
        "Esta compilación es de depuración (Debug) y las DLL de OR-Tools son de release; "
        "resolver corrompería la memoria del proceso de cálculo. Compila y ejecuta la "
        "aplicación en Release (CMAKE_BUILD_TYPE=Release) para generar horarios.");
    establecerEstado(avisoRelease, true);
    ScheduleTheme::showStyledMessage(this, QStringLiteral("Generación requiere Release"),
                                      avisoRelease, true);
    return;
#endif

    // Antes de generar, completa las aulas fijas que falten con aulas generales
    // libres del turno de cada curso. Si no se puede, se detiene con el detalle.
    if (m_usarAulasFijas && !completarAulasFijas(true))
        return;

    const GeneracionSolver::OpcionesUI opciones = leerOpciones();

    QString error;
    if (!validarConfiguracion(opciones, error)) {
        establecerEstado(error, true);
        ScheduleTheme::showStyledMessage(this, QStringLiteral("Configuración incompleta"), error, true);
        return;
    }

    const GeneracionSolver::Composicion composicion =
        GeneracionSolver::construirEntrada(*m_nucleo, opciones);

    if (!composicion.avisos.isEmpty()) {
        establecerEstado(QStringLiteral("Revisa la configuración antes de generar."), true);
        ScheduleTheme::showStyledMessage(
            this, QStringLiteral("Revisa la configuración"),
            composicion.avisos.join(QStringLiteral("\n")), true);
        return;
    }

    m_contexto = composicion.contexto;
    m_entradaActual = composicion.entrada;
    // Diagnóstico de la construcción (013, RF-8): el servicio lo usa para informar el estado
    // de cada preferencia y el cumplimiento agregado del resultado.
    m_preferenciasNoAplicadas = composicion.preferenciasNoAplicadas;

    m_btnGenerar->setEnabled(false);
    m_progreso->setVisible(true);
    establecerEstado(QStringLiteral("Generando horarios… puede tardar unos segundos."));
    // Huella de la instantánea que se envía: el servicio la compara al recibir la
    // respuesta para decidir si los datos quedaron obsoletos (spec 011, RF-6; la 013 añade
    // las preferencias intervinientes). Mismo camino de composición y mismas opciones.
    const QString huella =
        m_nucleo ? GeneracionSolver::huellaActual(*m_nucleo, opciones) : QString();
    m_servicio->generar(m_entradaActual, huella, m_preferenciasNoAplicadas);
}

void ScheduleGenerationWidget::onGeneracionFinalizada()
{
    if (m_progreso)
        m_progreso->setVisible(false);
    if (m_btnGenerar)
        m_btnGenerar->setEnabled(true);

    if (!m_servicio)
        return;

    const ResultadoGeneracion& resultado = m_servicio->ultimoResultado();
    if (!resultado.presentable) {
        QString mensaje = resultado.mensaje;
        if (mensaje.isEmpty())
            mensaje = QStringLiteral("No se pudo generar el horario.");
        establecerEstado(mensaje, true);
        ScheduleTheme::showStyledMessage(this, QStringLiteral("No se pudo generar el horario"),
                                         mensaje, true);
        return;
    }

    const QJsonObject datos =
        GeneracionSolver::aFormatoVisualizacion(resultado.horario, m_contexto);
    const QString ruta = guardarHorario(datos);

    if (ruta.isEmpty()) {
        establecerEstado(QStringLiteral("Horario generado, pero no se pudo guardar el archivo."),
                         true);
    } else {
        establecerEstado(QStringLiteral("Horario generado y guardado."));
    }

    QString mensaje = QStringLiteral(
        "El horario se generó correctamente y ya está disponible en la sección "
        "«Visualización de Horarios», donde puedes revisarlo y editarlo.");
    if (!ruta.isEmpty())
        mensaje += QStringLiteral("\n\nArchivo: %1").arg(QDir::toNativeSeparators(ruta));

    ScheduleTheme::showStyledMessage(this, QStringLiteral("Horario generado"), mensaje, false);
    emit horarioGenerado(datos, ruta);
}

QString ScheduleGenerationWidget::guardarHorario(const QJsonObject& datos) const
{
    if (m_schedulesDir.isEmpty())
        return QString();

    QDir dir(m_schedulesDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return QString();

    const QString nombre = QStringLiteral("horario_%1.json")
                               .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_hhmmss")));
    const QString ruta = dir.filePath(nombre);

    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QString();
    archivo.write(QJsonDocument(datos).toJson(QJsonDocument::Indented));
    archivo.close();
    return ruta;
}

void ScheduleGenerationWidget::onCargarPreset()
{
    const QString ruta = QFileDialog::getOpenFileName(
        this, QStringLiteral("Cargar preset"), QString(), QStringLiteral("Preset (*.json)"));
    if (ruta.isEmpty())
        return;

    const auto resultado = CargadorConfiguracionSolver::cargar(ruta);
    if (!resultado.ok) {
        ScheduleTheme::showStyledMessage(this, QStringLiteral("No se pudo cargar el preset"),
                                         resultado.mensajeError, true);
        return;
    }

    const SolverConfig& config = resultado.valor;
    GeneracionSolver::OpcionesUI opciones;
    opciones.version = config.version;
    // La duración ya NO se lee del preset (spec 011): es global y se lee del núcleo.
    opciones.numDias = config.dimensiones.num_dias;
    opciones.numSlotsDia = config.dimensiones.num_slots_dia;
    opciones.usarAulasFijas = config.aula_fija;

    for (const CursoSolverConfig& curso : config.cursos) {
        GeneracionSolver::ParametrosCurso pc;
        pc.plan = curso.plan;
        pc.turno = curso.turno;
        pc.numEstudiantes = curso.num_estudiantes;
        opciones.cursos.insert(nombreCurso(curso.anio, curso.seccion), pc);
    }

    // El preset referencia las materias suplentes por índice al pool global; se
    // traducen a nombre con el mismo orden que usa la entrada (materias del núcleo).
    QStringList nombresMaterias;
    if (m_nucleo) {
        if (const auto materias = m_nucleo->listarMaterias(); materias.ok)
            for (const MateriaDTO& m : materias.valor)
                nombresMaterias << m.nombre;
    }

    for (const ProfesorSolverConfig& profesor : config.profesores) {
        GeneracionSolver::ParametrosDocente pd;
        pd.horasRequeridas = profesor.horas_requeridas;
        pd.horasAula = profesor.horas_aula;
        pd.turno = profesor.turno;
        pd.plan = profesor.plan;
        pd.anios = profesor.anios;
        for (const MateriaSuplente& suplente : profesor.materias_suplente) {
            const QString nombre = nombresMaterias.value(suplente.materiaIDx);
            if (!nombre.isEmpty())
                pd.materiasSuplentes.append(
                    GeneracionSolver::MateriaSeleccion{nombre, suplente.plan});
        }
        opciones.docentes.insert(profesor.nombre, pd);
    }

    aplicarOpciones(opciones);
    establecerEstado(QStringLiteral("Preset cargado."));
}

void ScheduleGenerationWidget::onGuardarPreset()
{
    if (!m_nucleo)
        return;

    const GeneracionSolver::OpcionesUI opciones = leerOpciones();
    const GeneracionSolver::Composicion composicion =
        GeneracionSolver::construirEntrada(*m_nucleo, opciones);

    const auto config = SolverConfig::fromJson(composicion.entrada);
    if (!config.ok) {
        ScheduleTheme::showStyledMessage(
            this, QStringLiteral("No se pudo preparar el preset"),
            QStringLiteral("La configuración actual no es válida:\n\n%1").arg(config.mensajeError),
            true);
        return;
    }

    const QString ruta = QFileDialog::getSaveFileName(
        this, QStringLiteral("Guardar preset"), QStringLiteral("preset.json"),
        QStringLiteral("Preset (*.json)"));
    if (ruta.isEmpty())
        return;

    const auto guardado = CargadorConfiguracionSolver::guardar(ruta, config.valor);
    if (!guardado.ok) {
        ScheduleTheme::showStyledMessage(this, QStringLiteral("No se pudo guardar el preset"),
                                         guardado.mensajeError, true);
        return;
    }
    establecerEstado(QStringLiteral("Preset guardado."));
}

#else // !GESTOR_TIENE_BACKEND

ScheduleGenerationWidget::ScheduleGenerationWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* etiqueta = new QLabel(
        QStringLiteral("La generación de horarios no está disponible en esta "
                       "configuración (backend desactivado)."),
        this);
    etiqueta->setAlignment(Qt::AlignCenter);
    etiqueta->setWordWrap(true);
    layout->addWidget(etiqueta);
}

ScheduleGenerationWidget::~ScheduleGenerationWidget() = default;
void ScheduleGenerationWidget::setNucleoDatos(NucleoDatos*) {}
void ScheduleGenerationWidget::setClient(InternalClient*) {}
void ScheduleGenerationWidget::setSchedulesDirectory(const QString&) {}
void ScheduleGenerationWidget::actualizarTema(bool) {}
void ScheduleGenerationWidget::recargarDesdeNucleo() {}
void ScheduleGenerationWidget::onGenerarClicked() {}
void ScheduleGenerationWidget::onGeneracionFinalizada() {}
void ScheduleGenerationWidget::onCargarPreset() {}
void ScheduleGenerationWidget::onGuardarPreset() {}

#endif // GESTOR_TIENE_BACKEND
