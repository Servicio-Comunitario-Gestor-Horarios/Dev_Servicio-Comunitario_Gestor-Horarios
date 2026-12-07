/**
 * @file schedule_grid_dialog.cpp
 * @brief Implementación de la base compartida de los diálogos de horarios.
 */

#include "schedule_grid_dialog.hpp"
#include "schedule_block_dialog.hpp"
#include "schedule_theme.hpp"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QStandardPaths>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "backend/services/NucleoDatos.hpp"
#include "services/horario_archivo.hpp"

using namespace ScheduleTheme;

namespace {

constexpr int kTimeColW = 116;
constexpr int kDayColW  = 150;   // ancho de referencia si aún no hay tamaño visible
constexpr int kDayColWMin = 120;
constexpr int kHeaderH  = 46;
constexpr int kRowH     = 74;    // alto de referencia si aún no hay tamaño visible
constexpr int kRowHMin  = 50;
constexpr int kRecessH  = 36;
constexpr int kDays     = 5;

const char* kDragMime = "application/x-gestor-horario-bloque";

QString elideText(const QString& text, const QFont& font, int width)
{
    if (text.isEmpty()) return text;
    const QFontMetrics fm(font);
    return fm.elidedText(text, Qt::ElideRight, width);
}

} // namespace

ScheduleGridDialog::ScheduleGridDialog(const QJsonObject& rootData, bool showCourse, QWidget* parent)
    : QDialog(parent)
    , m_data(rootData)
    , m_showCourse(showCourse)
    , m_ultimoGuardado(rootData)
{
    setModal(true);
    // La ventana se abre maximizada desde la vista de horarios, pero debe poder
    // restaurarse, moverse y redimensionarse: la rejilla recalcula sus celdas.
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint
                                | Qt::WindowMinimizeButtonHint);
    setSizeGripEnabled(true);
    setMinimumSize(860, 560);
    resize(1240, 860);
}

// ─────────────────────────────────────────────────────────────────────────────
// Construcción de piezas
// ─────────────────────────────────────────────────────────────────────────────

QWidget* ScheduleGridDialog::buildGridCard(QWidget* parent)
{
    const Palette p = current();

    QFrame* card = new QFrame(parent);
    card->setObjectName("ScheduleCard");
    QVBoxLayout* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 10, 10, 10);
    cardLayout->setSpacing(8);

    cardLayout->addWidget(buildEditBar(card));
    cardLayout->addWidget(buildConflictosPanel(card));

    // Sin QGraphicsDropShadowEffect: la cuadrícula tiene decenas de widgets que
    // se repintan al pasar el cursor; un efecto aquí forzaría un renderizado
    // fuera de pantalla continuo. La elevación se logra con borde y fondo.
    m_gridScroll = new QScrollArea(card);
    m_gridScroll->setObjectName("GridScroll");
    m_gridScroll->setFrameShape(QFrame::NoFrame);
    m_gridScroll->setWidgetResizable(false);
    m_gridScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_gridScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_gridHost = new QWidget(m_gridScroll);
    m_gridHost->setObjectName("GridHost");
    m_gridHost->setStyleSheet(QString("QWidget#GridHost { background: %1; }").arg(p.border));

    m_scheduleGrid = new QGridLayout(m_gridHost);
    m_scheduleGrid->setSpacing(1);
    m_scheduleGrid->setContentsMargins(0, 0, 0, 0);

    m_gridScroll->setWidget(m_gridHost);
    m_gridScroll->viewport()->setAutoFillBackground(false);
    m_gridScroll->viewport()->installEventFilter(this);
    cardLayout->addWidget(m_gridScroll);
    card->setMinimumWidth(480);
    return card;
}

QWidget* ScheduleGridDialog::buildLegendCard(QWidget* parent)
{
    // Leyenda lateral: solo las materias del horario que se está viendo.
    QFrame* legendCard = new QFrame(parent);
    legendCard->setObjectName("LegendCard");
    applyShadow(legendCard, darkMode(), 22, 6);
    legendCard->setMinimumHeight(150);
    legendCard->setMaximumHeight(340);

    QVBoxLayout* legendLayout = new QVBoxLayout(legendCard);
    legendLayout->setContentsMargins(16, 12, 16, 12);
    legendLayout->setSpacing(8);

    auto* legendTitle = new QLabel("LEYENDA", legendCard);
    legendTitle->setObjectName("LegendTitle");
    legendLayout->addWidget(legendTitle, 0, Qt::AlignLeft);

    m_legendScroll = new QScrollArea(legendCard);
    m_legendScroll->setObjectName("LegendScroll");
    m_legendScroll->setFrameShape(QFrame::NoFrame);
    m_legendScroll->setWidgetResizable(true);
    m_legendScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_legendScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_legendHost = new QWidget(m_legendScroll);
    m_legendHost->setObjectName("LegendHost");
    m_legendHost->setStyleSheet(QStringLiteral("background: transparent;"));
    m_legendLayout = new QVBoxLayout(m_legendHost);
    m_legendLayout->setContentsMargins(0, 0, 0, 0);
    m_legendLayout->setSpacing(5);

    m_legendScroll->setWidget(m_legendHost);
    m_legendScroll->viewport()->setAutoFillBackground(false);
    legendLayout->addWidget(m_legendScroll, 1);
    return legendCard;
}

QWidget* ScheduleGridDialog::buildEditBar(QWidget* parent)
{
    auto* bar = new QWidget(parent);
    auto* outer = new QVBoxLayout(bar);
    outer->setContentsMargins(2, 0, 2, 0);
    outer->setSpacing(4);

    auto* lay = new QHBoxLayout();
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);
    outer->addLayout(lay);

    m_btnAgregar = new QPushButton(QStringLiteral("＋  Agregar clase"), bar);
    m_btnAgregar->setObjectName(QStringLiteral("EditPrimaryBtn"));
    m_btnEditar = new QPushButton(QStringLiteral("Editar"), bar);
    m_btnEditar->setObjectName(QStringLiteral("EditGhostBtn"));
    m_btnEliminar = new QPushButton(QStringLiteral("Eliminar"), bar);
    m_btnEliminar->setObjectName(QStringLiteral("EditGhostBtn"));
    m_btnDeshacer = new QPushButton(QStringLiteral("Deshacer"), bar);
    m_btnDeshacer->setObjectName(QStringLiteral("EditGhostBtn"));
    m_btnGuardar = new QPushButton(QStringLiteral("Guardar cambios"), bar);
    m_btnGuardar->setObjectName(QStringLiteral("EditSaveBtn"));
    m_btnCerrar = new QPushButton(QStringLiteral("Cerrar"), bar);
    m_btnCerrar->setObjectName(QStringLiteral("EditCloseBtn"));
    m_lblEstado = new QLabel(bar);
    m_lblEstado->setObjectName(QStringLiteral("EditStatus"));

    for (QPushButton* b : {m_btnAgregar, m_btnEditar, m_btnEliminar, m_btnDeshacer,
                           m_btnGuardar, m_btnCerrar}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setMinimumHeight(34);
    }
    m_btnGuardar->setToolTip(QStringLiteral("Guardar los cambios en el archivo del horario"));
    m_btnCerrar->setToolTip(QStringLiteral("Cerrar el editor (guarda antes si hay cambios)"));

    lay->addWidget(m_btnAgregar);
    lay->addWidget(m_btnEditar);
    lay->addWidget(m_btnEliminar);
    lay->addWidget(m_btnDeshacer);
    lay->addStretch();
    lay->addWidget(m_lblEstado);
    lay->addWidget(m_btnGuardar);
    lay->addWidget(m_btnCerrar);

    m_lblSeleccion = new QLabel(bar);
    m_lblSeleccion->setObjectName(QStringLiteral("EditSelection"));
    m_lblSeleccion->setWordWrap(true);
    outer->addWidget(m_lblSeleccion);

    connect(m_btnAgregar, &QPushButton::clicked, this, &ScheduleGridDialog::agregarClase);
    connect(m_btnEditar, &QPushButton::clicked, this, &ScheduleGridDialog::editarClase);
    connect(m_btnEliminar, &QPushButton::clicked, this, &ScheduleGridDialog::eliminarClase);
    connect(m_btnDeshacer, &QPushButton::clicked, this, &ScheduleGridDialog::deshacer);
    connect(m_btnGuardar, &QPushButton::clicked, this, &ScheduleGridDialog::guardarCambios);
    connect(m_btnCerrar, &QPushButton::clicked, this, &ScheduleGridDialog::reject);

    actualizarBarraEdicion();
    return bar;
}

QWidget* ScheduleGridDialog::buildConflictosPanel(QWidget* parent)
{
    m_conflictosPanel = new QFrame(parent);
    m_conflictosPanel->setObjectName(QStringLiteral("ConflictosPanel"));
    auto* lay = new QVBoxLayout(m_conflictosPanel);
    lay->setContentsMargins(10, 6, 10, 6);
    lay->setSpacing(4);

    m_conflictosTitulo = new QLabel(m_conflictosPanel);
    m_conflictosTitulo->setObjectName(QStringLiteral("ConflictosTitle"));
    lay->addWidget(m_conflictosTitulo);

    m_conflictosLista = new QListWidget(m_conflictosPanel);
    m_conflictosLista->setObjectName(QStringLiteral("ConflictosList"));
    m_conflictosLista->setMaximumHeight(110);
    m_conflictosLista->setAlternatingRowColors(false);
    m_conflictosLista->setSelectionMode(QAbstractItemView::SingleSelection);
    lay->addWidget(m_conflictosLista);

    connect(m_conflictosLista, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* item) {
                if (!item) return;
                const int idx = item->data(Qt::UserRole).toInt();
                if (idx < 0 || idx >= m_conflictos.size()) return;
                const ScheduleEditing::Conflicto& c = m_conflictos.at(idx);
                if (c.seccion == currentRef().name) {
                    seleccionarFranja(c.dia, c.franja);
                } else {
                    ScheduleTheme::showStyledMessage(
                        this, QStringLiteral("Conflicto en otra sección"),
                        QStringLiteral("El conflicto está en «%1»: %2")
                            .arg(c.seccion, c.mensaje),
                        true);
                }
            });

    return m_conflictosPanel;
}

void ScheduleGridDialog::rebuildConflictosPanel()
{
    if (!m_conflictosLista || !m_conflictosTitulo) return;

    m_conflictosLista->clear();
    QSet<QString> vistos;
    for (int i = 0; i < m_conflictos.size(); ++i) {
        const ScheduleEditing::Conflicto& c = m_conflictos.at(i);
        if (vistos.contains(c.mensaje)) continue;
        vistos.insert(c.mensaje);
        auto* item = new QListWidgetItem(
            QStringLiteral("%1 · %2 · %3")
                .arg(c.seccion, ScheduleEditing::nombreDia(c.dia), c.mensaje),
            m_conflictosLista);
        item->setData(Qt::UserRole, i);
    }

    const int total = vistos.size();
    m_conflictosTitulo->setText(total == 0
        ? QStringLiteral("Conflictos: sin conflictos")
        : QStringLiteral("Conflictos: %1").arg(total));
    m_conflictosTitulo->setStyleSheet(
        QStringLiteral("font-weight:700; color:%1;")
            .arg(total == 0 ? current().success
                            : (ScheduleEditing::tieneBloqueantes(m_conflictos)
                                   ? current().danger
                                   : current().warning)));
}

void ScheduleGridDialog::setNucleoDatos(NucleoDatos* nucleo)
{
    m_nucleo = nucleo;
    m_catalogosValidos = false;
    m_conflictosDirty = true;
    rebuildGrid();
}

void ScheduleGridDialog::setArchivo(const QString& ruta)
{
    m_rutaArchivo = ruta;
    actualizarBarraEdicion();
}

ScheduleEditing::Catalogos ScheduleGridDialog::catalogos() const
{
    if (m_catalogosValidos)
        return m_catalogosCache;

    m_catalogosCache = ScheduleEditing::Catalogos{};
    m_catalogosValidos = true;
    if (!m_nucleo)
        return m_catalogosCache;

    if (const auto docentes = m_nucleo->listarDocentes(); docentes.ok) {
        for (const ProfesorDTO& p : docentes.valor) {
            ScheduleEditing::DocenteCatalogo d;
            d.nombre = p.nombre;
            for (const DisponibilidadDTO& disp : p.disponibilidad)
                d.disponibilidad.append(disp.franja);
            m_catalogosCache.docentes.append(d);
        }
    }
    if (const auto materias = m_nucleo->listarMaterias(); materias.ok) {
        for (const MateriaDTO& m : materias.valor)
            m_catalogosCache.materias.append(
                ScheduleEditing::MateriaCatalogo{m.nombre, m.idTipoAula, m.tipoAula});
    }
    if (const auto aulas = m_nucleo->listarAulas(); aulas.ok) {
        for (const AulaDTO& a : aulas.valor)
            m_catalogosCache.aulas.append(
                ScheduleEditing::AulaCatalogo{a.nombre, a.idTipoAula, a.tipoAula});
    }
    return m_catalogosCache;
}

void ScheduleGridDialog::actualizarConflictos()
{
    m_conflictos = ScheduleEditing::conflictosGlobales(m_data, catalogos());
    m_conflictosDirty = false;
    rebuildConflictosPanel();
}

QVector<ScheduleEditing::Conflicto> ScheduleGridDialog::conflictosEn(
    const QString& seccion, int day, int slot) const
{
    QVector<ScheduleEditing::Conflicto> out;
    for (const ScheduleEditing::Conflicto& c : m_conflictos)
        if (c.seccion == seccion && c.dia == day && c.franja == slot)
            out.append(c);
    return out;
}

void ScheduleGridDialog::actualizarBarraEdicion()
{
    if (!m_btnGuardar || !m_lblEstado)
        return;

    const bool dirty = documentoModificado();
    m_btnGuardar->setEnabled(dirty);
    m_btnDeshacer->setEnabled(!m_deshacer.isEmpty());
    m_btnGuardar->setToolTip(m_rutaArchivo.isEmpty()
                                 ? QStringLiteral("Guardar el horario en un archivo JSON…")
                                 : QStringLiteral("Guardar en %1").arg(m_rutaArchivo));

    bool haySeleccion = false;
    if (m_seleccionDia > 0 && m_seleccionSlot >= 0)
        haySeleccion = !ScheduleModel::getBlock(
                            ScheduleModel::scheduleOf(m_data, currentRef()),
                            m_seleccionDia, m_seleccionSlot)
                            .isEmpty();
    m_btnEditar->setEnabled(haySeleccion);
    m_btnEliminar->setEnabled(haySeleccion);

    const Palette p = current();
    QString texto;
    QString color = p.success;
    bool duro = false;
    QSet<QString> unicos;
    for (const ScheduleEditing::Conflicto& c : m_conflictos) {
        unicos.insert(c.mensaje);
        if (c.tipo == ScheduleEditing::TipoConflicto::DocenteOcupado
            || c.tipo == ScheduleEditing::TipoConflicto::AulaOcupada)
            duro = true;
    }

    if (!unicos.isEmpty()) {
        texto = QStringLiteral("%1 conflicto%2")
                    .arg(unicos.size())
                    .arg(unicos.size() == 1 ? QString() : QStringLiteral("s"));
        color = duro ? p.danger : p.warning;
        QStringList detalles;
        for (const QString& m : unicos)
            detalles << QStringLiteral("• ") + m;
        m_lblEstado->setToolTip(detalles.join(QStringLiteral("\n")));
    } else if (dirty) {
        texto = QStringLiteral("Cambios sin guardar");
        color = p.warning;
        m_lblEstado->setToolTip(m_rutaArchivo.isEmpty()
                                    ? QStringLiteral("El horario aún no tiene archivo.")
                                    : QStringLiteral("Pendiente de guardar en %1")
                                          .arg(m_rutaArchivo));
    } else {
        texto = QStringLiteral("Guardado");
        color = p.success;
        m_lblEstado->setToolTip(m_rutaArchivo);
    }

    m_lblEstado->setText(texto);
    m_lblEstado->setStyleSheet(
        QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
            .arg(color));

    if (m_lblSeleccion) {
        if (m_seleccionDia <= 0 || m_seleccionSlot < 0) {
            m_lblSeleccion->setText(
                QStringLiteral("Selecciona un bloque o una franja vacía."));
            m_lblSeleccion->setStyleSheet(
                QStringLiteral("color: %1; font-size: 12px;").arg(p.textMuted));
        } else {
            const ScheduleModel::Ref ref = currentRef();
            const ScheduleModel::Block b =
                ScheduleModel::getBlock(ScheduleModel::scheduleOf(m_data, ref),
                                        m_seleccionDia, m_seleccionSlot);
            const QString ubicacion =
                QStringLiteral("%1 · %2, %3")
                    .arg(ref.name,
                         ScheduleEditing::nombreDia(m_seleccionDia),
                         ScheduleEditing::etiquetaDeFranja(m_data, ref, m_seleccionSlot));
            if (b.isEmpty()) {
                m_lblSeleccion->setText(
                    QStringLiteral("Franja vacía · %1 · puedes agregar una clase.")
                        .arg(ubicacion));
                m_lblSeleccion->setStyleSheet(
                    QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
                        .arg(p.accentStrong));
            } else {
                m_lblSeleccion->setText(
                    QStringLiteral("Seleccionado · %1 · %2").arg(ubicacion, b.materia));
                m_lblSeleccion->setStyleSheet(
                    QStringLiteral("color: %1; font-size: 12px; font-weight: 600;")
                        .arg(p.accentStrong));
            }
        }
    }
}

void ScheduleGridDialog::seleccionarFranja(int dia, int slot)
{
    m_seleccionDia = dia;
    m_seleccionSlot = slot;
    const int h = m_gridScroll ? m_gridScroll->horizontalScrollBar()->value() : 0;
    const int v = m_gridScroll ? m_gridScroll->verticalScrollBar()->value() : 0;
    rebuildGrid();
    if (m_gridScroll) {
        m_gridScroll->horizontalScrollBar()->setValue(h);
        m_gridScroll->verticalScrollBar()->setValue(v);
    }
    actualizarBarraEdicion();
}

void ScheduleGridDialog::empujarDeshacer()
{
    m_deshacer.append(m_data);
    while (m_deshacer.size() > 20)
        m_deshacer.removeFirst();
}

void ScheduleGridDialog::aplicarPlan(const ScheduleEditing::Plan& plan)
{
    if (plan.seccion.trimmed().isEmpty())
        return;

    empujarDeshacer();
    ScheduleEditing::aplicar(m_data, plan);
    m_conflictosDirty = true;
    m_seleccionDia = 0;
    m_seleccionSlot = -1;
    rebuildGrid();
    rebuildLegend();
    emitModified();
    actualizarBarraEdicion();
    persistir();
}

void ScheduleGridDialog::agregarClase()
{
    const int dia = m_seleccionDia > 0 ? m_seleccionDia : 1;
    const int franja = m_seleccionSlot >= 0 ? m_seleccionSlot : 0;
    ScheduleBlockDialog dialogo(m_data, currentRef(), {}, dia, franja, true,
                                catalogos(), this);
    if (dialogo.exec() != QDialog::Accepted)
        return;
    aplicarPlan(dialogo.plan());
}

void ScheduleGridDialog::editarClase()
{
    if (m_seleccionDia <= 0 || m_seleccionSlot < 0) {
        showStyledMessage(this, QStringLiteral("Selecciona una clase"),
                          QStringLiteral("Haz clic o doble clic sobre una clase para editarla."),
                          true);
        return;
    }

    const ScheduleModel::Ref ref = currentRef();
    const ScheduleModel::Block bloque =
        ScheduleModel::getBlock(ScheduleModel::scheduleOf(m_data, ref),
                                m_seleccionDia, m_seleccionSlot);
    if (bloque.isEmpty()) {
        showStyledMessage(this, QStringLiteral("Sin clase"),
                          QStringLiteral("Esa franja no tiene una clase."), true);
        return;
    }
    if (ScheduleEditing::seccionDe(ref, bloque).isEmpty()) {
        showStyledMessage(
            this, QStringLiteral("Sección no identificada"),
            QStringLiteral("No se pudo identificar la sección de esta clase. "
                           "Edítala desde la vista de estudiantes."),
            true);
        return;
    }

    ScheduleBlockDialog dialogo(m_data, ref, bloque, m_seleccionDia,
                                m_seleccionSlot, false, catalogos(), this);
    if (dialogo.exec() != QDialog::Accepted)
        return;
    aplicarPlan(dialogo.plan());
}

void ScheduleGridDialog::eliminarClase()
{
    if (m_seleccionDia <= 0 || m_seleccionSlot < 0) {
        showStyledMessage(this, QStringLiteral("Selecciona una clase"),
                          QStringLiteral("Haz clic o doble clic sobre una clase para eliminarla."),
                          true);
        return;
    }

    const ScheduleModel::Ref ref = currentRef();
    const QJsonObject sched = ScheduleModel::scheduleOf(m_data, ref);
    const ScheduleModel::Block bloque =
        ScheduleModel::getBlock(sched, m_seleccionDia, m_seleccionSlot);
    if (bloque.isEmpty())
        return;

    const QString seccion = ScheduleEditing::seccionDe(ref, bloque);
    if (seccion.isEmpty()) {
        showStyledMessage(
            this, QStringLiteral("Sección no identificada"),
            QStringLiteral("No se pudo identificar la sección de esta clase."), true);
        return;
    }

    if (QMessageBox::question(
            this, QStringLiteral("Eliminar clase"),
            QStringLiteral("¿Eliminar «%1» de «%2»?").arg(bloque.materia, seccion),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes)
        return;

    ScheduleEditing::Plan plan;
    plan.tipo = ScheduleEditing::TipoEdicion::Eliminar;
    plan.seccion = seccion;
    plan.antes = bloque;
    plan.dia = m_seleccionDia;
    plan.franja = m_seleccionSlot;
    plan.largo = ScheduleModel::largoDeTramoEn(
        sched, ScheduleModel::rowsFor(m_data, ref), m_seleccionDia,
        m_seleccionSlot);
    aplicarPlan(plan);
}

void ScheduleGridDialog::abrirEditor(int day, int slot)
{
    m_seleccionDia = day;
    m_seleccionSlot = slot;
    actualizarBarraEdicion();

    const ScheduleModel::Block bloque =
        ScheduleModel::getBlock(ScheduleModel::scheduleOf(m_data, currentRef()),
                                day, slot);
    if (bloque.isEmpty())
        agregarClase();
    else
        editarClase();
}

void ScheduleGridDialog::deshacer()
{
    if (m_deshacer.isEmpty())
        return;
    m_data = m_deshacer.takeLast();
    m_conflictosDirty = true;
    m_seleccionDia = 0;
    m_seleccionSlot = -1;
    rebuildGrid();
    rebuildLegend();
    emitModified();
    actualizarBarraEdicion();
    persistir();
}

bool ScheduleGridDialog::persistir()
{
    if (!documentoModificado())
        return true;

    QString ruta = m_rutaArchivo;
    if (ruta.isEmpty()) {
        QString directorio =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (directorio.isEmpty())
            directorio = QDir::homePath();
        directorio += QStringLiteral("/schedules");
        QDir().mkpath(directorio);
        ruta = QFileDialog::getSaveFileName(
            this, QStringLiteral("Guardar horario"),
            directorio + QStringLiteral("/horario_editado.json"),
            QStringLiteral("Horario JSON (*.json)"));
        if (ruta.isEmpty())
            return false;
        if (!ruta.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            ruta += QStringLiteral(".json");
    }

    const auto resultado = HorarioArchivo::guardar(ruta, m_data, !m_respaldoHecho);
    if (!resultado.ok) {
        QMessageBox::warning(this, QStringLiteral("No se pudo guardar"),
                             resultado.error);
        return false;
    }

    m_rutaArchivo = ruta;
    m_respaldoHecho = true;
    m_ultimoGuardado = m_data;
    actualizarBarraEdicion();
    emit scheduleSaved(m_data, m_rutaArchivo);
    return true;
}

bool ScheduleGridDialog::guardarCambios()
{
    actualizarConflictos();

    QSet<QString> unicos;
    for (const ScheduleEditing::Conflicto& c : m_conflictos)
        unicos.insert(c.mensaje);
    if (!unicos.isEmpty()) {
        QStringList detalles;
        for (const QString& m : unicos)
            detalles << QStringLiteral("• ") + m;
        if (QMessageBox::question(
                this, QStringLiteral("Conflictos de horario"),
                QStringLiteral("El horario tiene conflictos:\n\n%1\n\n"
                               "¿Guardar de todos modos?")
                    .arg(detalles.join(QStringLiteral("\n"))),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes)
            return false;
    }

    QString ruta = m_rutaArchivo;
    if (ruta.isEmpty()) {
        QString directorio =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (directorio.isEmpty())
            directorio = QDir::homePath();
        directorio += QStringLiteral("/schedules");
        QDir().mkpath(directorio);
        ruta = QFileDialog::getSaveFileName(
            this, QStringLiteral("Guardar horario"),
            directorio + QStringLiteral("/horario_editado.json"),
            QStringLiteral("Horario JSON (*.json)"));
        if (ruta.isEmpty())
            return false;
        if (!ruta.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            ruta += QStringLiteral(".json");
    }

    const auto resultado = HorarioArchivo::guardar(ruta, m_data, !m_respaldoHecho);
    if (!resultado.ok) {
        QMessageBox::warning(this, QStringLiteral("No se pudo guardar"),
                             resultado.error);
        return false;
    }

    m_rutaArchivo = ruta;
    m_respaldoHecho = true;
    m_ultimoGuardado = m_data;
    actualizarBarraEdicion();
    if (!resultado.respaldo.isEmpty()) {
        m_lblEstado->setToolTip(
            QStringLiteral("Respaldo del horario anterior: %1").arg(resultado.respaldo));
        QMessageBox::information(
            this, QStringLiteral("Horario guardado"),
            QStringLiteral("Se guardó el horario.\n\nRespaldo del anterior:\n%1")
                .arg(resultado.respaldo));
    }
    emit scheduleSaved(m_data, m_rutaArchivo);
    return true;
}

void ScheduleGridDialog::reject()
{
    if (documentoModificado()) {
        const auto respuesta = QMessageBox::question(
            this, QStringLiteral("Cambios sin guardar"),
            QStringLiteral("Hay cambios sin guardar en el horario. ¿Qué deseas hacer?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
            QMessageBox::Save);
        if (respuesta == QMessageBox::Cancel)
            return;
        if (respuesta == QMessageBox::Save && !guardarCambios())
            return;
        if (respuesta == QMessageBox::Discard) {
            m_data = m_ultimoGuardado;
            emitModified();
        }
    }
    QDialog::reject();
}

void ScheduleGridDialog::rebuildLegend()
{
    if (!m_legendLayout) return;

    while (QLayoutItem* item = m_legendLayout->takeAt(0)) {
        if (item->widget()) { item->widget()->hide(); item->widget()->deleteLater(); }
        delete item;
    }

    // Solo las materias del horario que se está viendo (docente o sección),
    // no todas las materias del centro.
    const QJsonObject schedule = ScheduleModel::scheduleOf(m_data, currentRef());
    QHash<QString, int> frecuencia;
    for (auto it = schedule.constBegin(); it != schedule.constEnd(); ++it) {
        const QJsonObject dia = it.value().toObject();
        for (auto jt = dia.constBegin(); jt != dia.constEnd(); ++jt) {
            const QString materia = ScheduleModel::parseBlock(jt.value()).materia.trimmed();
            if (!materia.isEmpty()) frecuencia[materia] += 1;
        }
    }

    QStringList subjects;
    subjects.reserve(frecuencia.size());
    for (auto it = frecuencia.constBegin(); it != frecuencia.constEnd(); ++it)
        subjects << it.key();
    std::sort(subjects.begin(), subjects.end(), [&frecuencia](const QString& a, const QString& b) {
        if (frecuencia.value(a) != frecuencia.value(b))
            return frecuencia.value(a) > frecuencia.value(b);
        return a.localeAwareCompare(b) < 0;
    });

    if (subjects.isEmpty()) {
        auto* vacio = new QLabel(QStringLiteral("Sin materias en este horario"), m_legendHost);
        vacio->setObjectName("LegendText");
        vacio->setWordWrap(true);
        m_legendLayout->addWidget(vacio);
        m_legendLayout->addStretch(1);
        return;
    }

    for (const QString& subject : subjects) {
        QWidget* row = new QWidget(m_legendHost);
        row->setObjectName("LegendItem");
        QHBoxLayout* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);

        QFrame* swatch = new QFrame(row);
        swatch->setFixedSize(14, 14);
        swatch->setStyleSheet(QString("background: %1; border-radius: 4px;")
                                  .arg(subjectColor(subject).name()));
        rowLayout->addWidget(swatch, 0, Qt::AlignVCenter);

        auto* text = new QLabel(subject, row);
        text->setObjectName("LegendText");
        text->setToolTip(subject);
        const QFontMetrics fm(text->font());
        text->setText(fm.elidedText(subject, Qt::ElideRight, 170));
        text->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        rowLayout->addWidget(text, 1);

        m_legendLayout->addWidget(row);
    }
    m_legendLayout->addStretch(1);
}

QFrame* ScheduleGridDialog::createBlockCell(int day, int slot, const ScheduleModel::Block& block,
                                           int span, const QString& rangoHoras)
{
    const Palette p = current();
    const bool seleccionada = (day == m_seleccionDia && slot == m_seleccionSlot);

    QFrame* cell = new QFrame(m_gridHost);
    cell->setObjectName("BlockCell");
    // Un bloque de varias franjas ocupa las filas de sus franjas (rowSpan).
    cell->setFixedSize(m_dayColW, span * m_rowH + (span - 1) * m_scheduleGrid->spacing());
    cell->setFrameShape(QFrame::NoFrame);
    cell->setProperty("day", day);
    cell->setProperty("slot", slot);
    cell->setProperty("hasBlock", !block.isEmpty());
    cell->setAcceptDrops(true);
    cell->installEventFilter(this);

    auto* lay = new QVBoxLayout(cell);
    lay->setContentsMargins(9, 7, 9, 7);
    lay->setSpacing(1);

    if (block.isEmpty()) {
        cell->setCursor(Qt::ArrowCursor);
        if (seleccionada) {
            cell->setStyleSheet(QString(
                "#BlockCell { background-color:%1; border:2px solid %2; border-radius:10px; }"
                "#BlockCell:hover { background-color:%3; border-color:%2; }")
                .arg(p.surface2, p.accent, p.surface3));
        } else {
            cell->setStyleSheet(QString(
                "#BlockCell { background-color:%1; border:1px dashed %2; border-radius:10px; }"
                "#BlockCell:hover { background-color:%3; border-color:%4; }")
                .arg(p.surface2, p.border, p.surface3, p.borderStrong));
        }
        auto* dash = new QLabel(seleccionada ? QStringLiteral("＋") : QStringLiteral("—"), cell);
        dash->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        dash->setAlignment(Qt::AlignCenter);
        dash->setStyleSheet(QString("color:%1; font-size:13px; background:transparent;")
                                .arg(p.textSubtle));
        lay->addWidget(dash, 1);
        return cell;
    }

    const QColor base = subjectColor(block.materia);
    const QColor hover = base.lighter(112);
    const QColor textColor = subjectTextColor(base);

    cell->setCursor(Qt::OpenHandCursor);
    cell->setStyleSheet(QString(
        "#BlockCell { background-color:%1; border:none; border-radius:10px; }"
        "#BlockCell:hover { background-color:%2; }")
        .arg(base.name(), hover.name()));

    const QString seccion = ScheduleEditing::seccionDe(currentRef(), block);
    const QVector<ScheduleEditing::Conflicto> conflictos =
        conflictosEn(seccion, day, slot);
    if (!conflictos.isEmpty()) {
        bool duro = false;
        QStringList mensajes;
        for (const ScheduleEditing::Conflicto& c : conflictos) {
            if (c.tipo == ScheduleEditing::TipoConflicto::DocenteOcupado
                || c.tipo == ScheduleEditing::TipoConflicto::AulaOcupada)
                duro = true;
            if (!mensajes.contains(c.mensaje))
                mensajes << c.mensaje;
        }
        const QColor borde = duro ? QColor(p.danger) : QColor(p.warning);
        cell->setStyleSheet(QString(
            "#BlockCell { background-color:%1; border:2px solid %2; border-radius:10px; }"
            "#BlockCell:hover { background-color:%3; border-color:%2; }")
            .arg(base.name(), borde.name(), hover.name()));
        cell->setToolTip(mensajes.join(QStringLiteral("\n")));
    }

    if (seleccionada) {
        cell->setStyleSheet(QString(
            "#BlockCell { background-color:%1; border:3px solid %2; border-radius:10px; }"
            "#BlockCell:hover { background-color:%3; border-color:%2; }")
            .arg(base.name(), p.accent, hover.name()));
    }

    // Materia
    auto* subject = new QLabel(cell);
    subject->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    subject->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    QFont subjectFont = subject->font();
    subjectFont.setBold(true);
    subjectFont.setPointSize(9);
    subject->setFont(subjectFont);
    subject->setStyleSheet(QString("color:%1; background:transparent;").arg(textColor.name()));
    subject->setText(elideText(block.materia, subjectFont, m_dayColW - 18));
    subject->setToolTip(block.materia);
    lay->addWidget(subject);

    // Profesor
    QString line2 = block.profesor;
    QString line3 = block.aula;
    if (m_showCourse && !block.curso.isEmpty()) {
        line3 = line3.isEmpty() ? block.curso : (line3 + "  ·  " + block.curso);
    }

    auto addMeta = [&](const QString& text, int alpha) {
        if (text.isEmpty()) return;
        auto* label = new QLabel(cell);
        label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        QFont f = label->font();
        f.setPointSize(7);
        label->setFont(f);
        QColor c = textColor;
        c.setAlpha(alpha);
        label->setStyleSheet(QString("color:%1; background:transparent;")
                                 .arg(c.name(QColor::HexArgb)));
        label->setText(elideText(text, f, m_dayColW - 18));
        label->setToolTip(text);
        lay->addWidget(label);
    };
    addMeta(line2, 232);   // profesor
    addMeta(line3, 205);   // aula (+ curso)
    if (span > 1 && !rangoHoras.isEmpty())
        addMeta(rangoHoras, 190);   // tiempo académico del bloque

    lay->addStretch(0);
    return cell;
}

// ─────────────────────────────────────────────────────────────────────────────
// Rejilla
// ─────────────────────────────────────────────────────────────────────────────

void ScheduleGridDialog::rebuildGrid()
{
    if (m_conflictosDirty)
        actualizarConflictos();

    const Palette p = current();
    const QStringList days = ScheduleModel::dayNames();
    const ScheduleModel::GridSpec grid = ScheduleModel::parseGrid(m_data);
    // Filas y columnas las describe el documento (o la plantilla histórica).
    const QVector<ScheduleModel::RowDef> rows = ScheduleModel::rowsFor(m_data, currentRef());
    const int numDias = grid.valida && grid.numDias > 0
                            ? qBound(1, grid.numDias, days.size())
                            : qMin(kDays, days.size());

    // Limpiar cuadrícula anterior
    QLayoutItem* item;
    while ((item = m_scheduleGrid->takeAt(0)) != nullptr) {
        if (item->widget()) { item->widget()->hide(); item->widget()->deleteLater(); }
        delete item;
    }

    const QString headStyle = QString(
        "background-color:%1; color:%2; font-weight:700; font-size:11px;"
        "letter-spacing:0.5px; border:none; border-radius:8px;")
        .arg(p.surface2, p.textSubtle);

    // Esquina + cabeceras
    auto* corner = new QLabel("HORA", m_gridHost);
    corner->setFixedSize(kTimeColW, kHeaderH);
    corner->setAlignment(Qt::AlignCenter);
    corner->setStyleSheet(headStyle);
    m_scheduleGrid->addWidget(corner, 0, 0);

    for (int d = 0; d < numDias; ++d) {
        auto* day = new QLabel(days.value(d).toUpper(), m_gridHost);
        day->setFixedSize(m_dayColW, kHeaderH);
        day->setAlignment(Qt::AlignCenter);
        day->setStyleSheet(headStyle);
        m_scheduleGrid->addWidget(day, 0, d + 1);
    }

    const QJsonObject schedule = ScheduleModel::scheduleOf(m_data, currentRef());

    // Las celdas se dimensionan para llenar el área visible (y se recalculan al
    // redimensionar o maximizar); si aún no hay tamaño, se usan las de referencia.
    int teachingRows = 0;
    int recessRows = 0;
    for (const ScheduleModel::RowDef& rd : rows)
        (rd.recess ? recessRows : teachingRows)++;

    m_numDias = numDias;
    m_teachingRows = teachingRows;
    m_recessRows = recessRows;

    int dayW = kDayColW;
    int rowH = kRowH;
    if (!computeCellSizes(dayW, rowH)) {
        dayW = kDayColW;
        rowH = kRowH;
    }
    m_dayColW = dayW;
    m_rowH = rowH;

    // Última fila que ya cubre un bloque de varias franjas, por día.
    QVector<int> cubierto(numDias + 1, 0);

    for (int r = 0; r < rows.size(); ++r) {
        const ScheduleModel::RowDef& rd = rows[r];
        const int gridRow = r + 1;

        if (rd.recess) {
            const QString nombreEvento = rd.nombre.isEmpty() ? rd.label : rd.nombre;
            const QColor colorEvento =
                nombreEvento.compare(QStringLiteral("Receso"), Qt::CaseInsensitive) == 0
                    ? p.warning
                    : p.accent;

            auto* cornerRecess = new QLabel(nombreEvento.left(2).toUpper(), m_gridHost);
            cornerRecess->setFixedSize(kTimeColW, kRecessH);
            cornerRecess->setAlignment(Qt::AlignCenter);
            cornerRecess->setStyleSheet(QString(
                "background-color:%1; color:%2; font-weight:700; font-size:10px;"
                "letter-spacing:1px; border:none; border-radius:8px;")
                .arg(p.surface2, colorEvento.name()));
            cornerRecess->setToolTip(QString("%1  ·  %2  ·  %3")
                                         .arg(nombreEvento.toUpper(), rd.turno, rd.detalle));
            m_scheduleGrid->addWidget(cornerRecess, gridRow, 0);

            auto* bar = new QFrame(m_gridHost);
            bar->setObjectName("RecessRow");
            bar->setFixedHeight(kRecessH);
            bar->setStyleSheet(QString(
                "#RecessRow { background-color:%1; border:1px dashed %2; border-radius:8px; }")
                .arg(p.surface2, colorEvento.name()));
            auto* barLayout = new QHBoxLayout(bar);
            barLayout->setContentsMargins(0, 0, 0, 0);
            // Cada evento lleva su nombre y su duración real (no siempre son 30 min).
            auto* barLabel = new QLabel(QString("%1   %2  ·  %3")
                                            .arg(nombreEvento.toUpper(), rd.turno, rd.detalle),
                                        bar);
            barLabel->setAlignment(Qt::AlignCenter);
            barLabel->setStyleSheet(QString(
                "color:%1; font-size:10px; font-weight:700; letter-spacing:2px; background:transparent;")
                .arg(colorEvento.name()));
            barLayout->addWidget(barLabel);
            m_scheduleGrid->addWidget(bar, gridRow, 1, 1, numDias);
            continue;
        }

        auto* timeLabel = new QLabel(m_gridHost);
        timeLabel->setFixedSize(kTimeColW, m_rowH);
        timeLabel->setAlignment(Qt::AlignCenter);
        timeLabel->setStyleSheet(QString(
            "background-color:%1; color:%2; font-weight:600; font-size:11px;"
            "border:none; border-radius:8px;")
            .arg(p.surface2, p.textMuted));
        timeLabel->setText(rd.label);
        timeLabel->setToolTip(rd.turno);
        m_scheduleGrid->addWidget(timeLabel, gridRow, 0);

        for (int d = 1; d <= numDias; ++d) {
            if (cubierto[d] >= gridRow) continue;   // ya lo pinta el bloque de arriba

            // Una clase de dos horas académicas es UN bloque en la rejilla.
            const int largo = ScheduleModel::largoDeTramo(schedule, rows, r, d);
            cubierto[d] = gridRow + largo - 1;

            const ScheduleModel::Block b = ScheduleModel::getBlock(schedule, d, rd.slot);

            QString rango;
            if (largo > 1) {
                const ScheduleModel::RowDef& ultima = rows[r + largo - 1];
                rango = ultima.horaFin.isEmpty()
                            ? QString("%1 franjas seguidas").arg(largo)
                            : QString("%1 - %2  ·  %3 h").arg(rd.horaInicio, ultima.horaFin)
                                  .arg(largo);
            }

            m_scheduleGrid->addWidget(createBlockCell(d, rd.slot, b, largo, rango),
                                      gridRow, d, largo, 1);
        }
    }

    // Tamaño determinista (ver nota histórica: sizeHint() puede dar 0x0 tras
    // reconstruir porque los widgets nuevos aún no están "visibles").
    const int gap = m_scheduleGrid->spacing();
    const int gridW = kTimeColW + numDias * m_dayColW + numDias * gap;
    const int gridH = kHeaderH + teachingRows * m_rowH + recessRows * kRecessH
                    + (teachingRows + recessRows) * gap;
    m_gridHost->setFixedSize(gridW, gridH);
    m_scheduleGrid->activate();

    m_lastViewportW = m_gridScroll ? m_gridScroll->viewport()->width() : -1;
    m_lastViewportH = m_gridScroll ? m_gridScroll->viewport()->height() : -1;

    // La leyenda sigue al horario que se está viendo.
    rebuildLegend();
    actualizarBarraEdicion();
}

bool ScheduleGridDialog::computeCellSizes(int& dayW, int& rowH) const
{
    if (!m_gridScroll || !m_scheduleGrid) return false;
    const int vw = m_gridScroll->viewport()->width();
    const int vh = m_gridScroll->viewport()->height();
    if (vw <= 0 || vh <= 0) return false;

    const int gap = m_scheduleGrid->spacing();
    const int numDias = qMax(1, m_numDias);
    const int teaching = qMax(1, m_teachingRows);
    const int recess = qMax(0, m_recessRows);

    dayW = qMax(kDayColWMin, (vw - kTimeColW - numDias * gap) / numDias);
    const int alto = vh - kHeaderH - recess * kRecessH - (teaching + recess) * gap;
    rowH = qMax(kRowHMin, alto / teaching);
    return true;
}

void ScheduleGridDialog::scheduleSizeRebuild()
{
    if (!m_sizeTimer) {
        m_sizeTimer = new QTimer(this);
        m_sizeTimer->setSingleShot(true);
        connect(m_sizeTimer, &QTimer::timeout, this,
                &ScheduleGridDialog::rebuildForViewportIfNeeded);
    }
    m_sizeTimer->start(60);
}

void ScheduleGridDialog::rebuildForViewportIfNeeded()
{
    if (!isVisible() || !m_scheduleGrid) return;
    const int vw = m_gridScroll->viewport()->width();
    const int vh = m_gridScroll->viewport()->height();
    if (vw == m_lastViewportW && vh == m_lastViewportH) return;

    int dayW = m_dayColW;
    int rowH = m_rowH;
    if (!computeCellSizes(dayW, rowH)) return;
    // Sin cambio de tamaño no se reconstruye (evita bucles con las barras de scroll).
    if (dayW == m_dayColW && rowH == m_rowH) return;
    rebuildGrid();
}

void ScheduleGridDialog::resetGridScroll()
{
    if (!m_gridScroll) return;
    QTimer::singleShot(0, this, [this]() {
        m_gridScroll->verticalScrollBar()->setValue(0);
        m_gridScroll->horizontalScrollBar()->setValue(0);
    });
}

int ScheduleGridDialog::blockCount() const
{
    return ScheduleModel::horasAsignadas(ScheduleModel::scheduleOf(m_data, currentRef()));
}

/** Clases que se pintan: las franjas seguidas de una misma clase cuentan una. */
int ScheduleGridDialog::visualBlockCount() const
{
    const ScheduleModel::GridSpec grid = ScheduleModel::parseGrid(m_data);
    const int numDias = grid.valida && grid.numDias > 0
                            ? qBound(1, grid.numDias, 7)
                            : qMin(kDays, ScheduleModel::dayNames().size());
    return ScheduleModel::bloquesVisuales(ScheduleModel::scheduleOf(m_data, currentRef()),
                                          ScheduleModel::rowsFor(m_data, currentRef()),
                                          numDias);
}

/** Turno del curso que se está viendo ("" para docentes o si no lo declara). */
QString ScheduleGridDialog::currentTurno() const
{
    return ScheduleModel::turnoDe(m_data, currentRef());
}

// ─────────────────────────────────────────────────────────────────────────────
// Arrastrar y soltar + conflictos
// ─────────────────────────────────────────────────────────────────────────────

void ScheduleGridDialog::startDrag(QFrame* cell, const QPoint& pos)
{
    if (!cell) return;

    QJsonObject payload;
    payload["day"] = cell->property("day").toInt();
    payload["slot"] = cell->property("slot").toInt();
    // Franja del bloque que se agarró (0 = la primera). El bloque se dibuja
    // entero bajo el puntero, así que al soltarlo ha de caer donde se ve.
    const int paso = m_rowH + m_scheduleGrid->spacing();
    const int span = qMax(1, (cell->height() + m_scheduleGrid->spacing()) / paso);
    payload["grab"] = qBound(0, pos.y() / paso, span - 1);

    auto* mime = new QMimeData();
    mime->setData(kDragMime, QJsonDocument(payload).toJson(QJsonDocument::Compact));

    auto* drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->setPixmap(cell->grab());
    drag->setHotSpot(pos);
    drag->exec(Qt::MoveAction);
}

bool ScheduleGridDialog::eventFilter(QObject* watched, QEvent* event)
{
    // El área visible cambió (maximizar, restaurar o arrastrar el borde): la
    // rejilla recalcula el tamaño de sus celdas para llenarla.
    if (m_gridScroll && watched == m_gridScroll->viewport()
        && event->type() == QEvent::Resize) {
        scheduleSizeRebuild();
        return false;
    }

    QFrame* cell = qobject_cast<QFrame*>(watched);

    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        if (cell) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                m_seleccionDia = cell->property("day").toInt();
                m_seleccionSlot = cell->property("slot").toInt();
                actualizarBarraEdicion();
                if (cell->property("hasBlock").toBool()) {
                    m_pressPos = me->pos();
                    m_pressCell = cell;
                    m_maybeDrag = true;
                } else {
                    m_maybeDrag = false;
                    m_pressCell = nullptr;
                }
            }
        }
        break;
    }
    case QEvent::MouseButtonDblClick: {
        if (cell) {
            const int day = cell->property("day").toInt();
            const int slot = cell->property("slot").toInt();
            m_seleccionDia = day;
            m_seleccionSlot = slot;
            m_maybeDrag = false;
            m_pressCell = nullptr;
            actualizarBarraEdicion();
            QTimer::singleShot(0, this, [this, day, slot]() {
                seleccionarFranja(day, slot);
                abrirEditor(day, slot);
            });
            return true;
        }
        break;
    }
    case QEvent::MouseMove: {
        if (m_maybeDrag && m_pressCell) {
            auto* me = static_cast<QMouseEvent*>(event);
            if ((me->buttons() & Qt::LeftButton)
                && (me->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
                QFrame* source = m_pressCell;
                m_maybeDrag = false;
                m_pressCell = nullptr;
                startDrag(source, me->pos());
                return true;
            }
        }
        break;
    }
    case QEvent::MouseButtonRelease: {
        const bool clicSinArrastre = m_maybeDrag;
        const bool celdaVacia = cell && !cell->property("hasBlock").toBool();
        const int day = m_seleccionDia;
        const int slot = m_seleccionSlot;
        m_maybeDrag = false;
        m_pressCell = nullptr;
        if (clicSinArrastre || celdaVacia) {
            QTimer::singleShot(0, this, [this, day, slot]() {
                seleccionarFranja(day, slot);
            });
        }
        break;
    }
    case QEvent::DragEnter: {
        auto* de = static_cast<QDragEnterEvent*>(event);
        if (de->mimeData()->hasFormat(kDragMime)) {
            de->acceptProposedAction();
            return true;
        }
        break;
    }
    case QEvent::DragMove: {
        auto* de = static_cast<QDragMoveEvent*>(event);
        if (de->mimeData()->hasFormat(kDragMime)) {
            de->acceptProposedAction();
            return true;
        }
        break;
    }
    case QEvent::Drop: {
        auto* de = static_cast<QDropEvent*>(event);
        if (cell && de->mimeData()->hasFormat(kDragMime)) {
            const QJsonObject payload =
                QJsonDocument::fromJson(de->mimeData()->data(kDragMime)).object();
            const int fromDay = payload.value("day").toInt();
            const int fromSlot = payload.value("slot").toInt();
            const int grab = payload.value("grab").toInt(0);
            const int toDay = cell->property("day").toInt();
            // La franja bajo el puntero dentro de la celda destino (0 si es una
            // franja suelta) menos la franja agarrada da la primera franja del
            // bloque: así el bloque cae donde se ve al soltarlo, no en la franja
            // del puntero (que en un bloque de dos horas desalineaba el
            // intercambio en una franja).
            const int paso = m_rowH + m_scheduleGrid->spacing();
            const int caida = static_cast<int>(de->position().y()) / paso;
            const int toSlot = cell->property("slot").toInt() + caida - grab;
            moveBlock(fromDay, fromSlot, toDay, toSlot);
            de->acceptProposedAction();
            return true;
        }
        break;
    }
    default:
        break;
    }

    return QDialog::eventFilter(watched, event);
}

void ScheduleGridDialog::moveBlock(int fromDay, int fromSlot, int toDay, int toSlot)
{
    if (fromDay == toDay && fromSlot == toSlot) return;

    const ScheduleModel::Ref origen = currentRef();
    const ScheduleModel::Block movida =
        ScheduleModel::getBlock(ScheduleModel::scheduleOf(m_data, origen),
                                fromDay, fromSlot);
    if (movida.isEmpty()) return;

    // La vista puede ser de un docente o de una sección. Las secciones son la
    // fuente canónica: el movimiento se aplica a la sección y después se
    // reconstruyen las copias de los docentes.
    const QString seccion = ScheduleEditing::seccionDe(origen, movida);
    const ScheduleModel::Ref self = ScheduleEditing::refSeccion(m_data, seccion);
    if (self.sectionIndex < 0) {
        ScheduleTheme::showStyledMessage(
            this, "Sección no identificada",
            QString("No se pudo identificar la sección de esta clase. "
                    "Muévela desde la vista de estudiantes."),
            true);
        return;
    }

    const QStringList days = ScheduleModel::dayNames();
    const QVector<ScheduleModel::RowDef> rows = ScheduleModel::rowsFor(m_data, self);
    const QJsonObject schedule = ScheduleModel::scheduleOf(m_data, self);

    // Una clase puede ocupar varias franjas seguidas (materia de dos horas
    // académicas): se mueve entera, así que el destino necesita hueco para todo.
    const int largo = ScheduleModel::largoDeTramoEn(schedule, rows, fromDay, fromSlot);

    if (!ScheduleModel::franjasSeguidas(rows, toSlot, largo)) {
        ScheduleTheme::showStyledMessage(
            this, "Sin hueco para el bloque",
            QString("Esta clase ocupa %1 franjas académicas seguidas y desde la franja "
                    "elegida no caben (un receso o el fin del turno las corta). Elige "
                    "una franja con espacio suficiente.")
                .arg(largo), true);
        return;
    }

    // Soltar la clase sobre franjas de OTRAS clases solo vale si esas clases caben
    // enteras en el destino; si alguna se extiende fuera, quedaría cortada (una
    // materia de dos horas pasaría a una). Se avisa y no se mueve nada.
    const ScheduleModel::Block movidaSeccion =
        ScheduleModel::getBlock(schedule, fromDay, fromSlot);
    const ScheduleModel::ParticionClase corta =
        ScheduleModel::parteUnaClase(m_data, self, fromDay, fromSlot, largo, toDay, toSlot);
    if (corta.parte) {
        ScheduleTheme::showStyledMessage(
            this, "El destino partiría una clase",
            QString("\"%1\" (%2 franja(s)) no cabe ahí: la franja de destino forma "
                    "parte de \"%3\", que ocupa %4 franjas seguidas, así que al mover "
                    "\"%1\" esa clase quedaría cortada.\n\n"
                    "Para desocupar el espacio, mueve primero \"%3\" entera, o suelta "
                    "\"%1\" sobre franjas libres.")
                .arg(movidaSeccion.materia)
                .arg(largo)
                .arg(corta.culpable.materia)
                .arg(corta.franjas),
            true);
        return;
    }

    const ScheduleModel::MovePlan plan =
        ScheduleModel::planMoveRun(m_data, self, fromDay, fromSlot, largo, toDay, toSlot);

    if (!plan.valid) return;   // celda origen vacía o mismo bloque

    auto slotLabel = [&](int slot) {
        for (const ScheduleModel::RowDef& rd : rows) {
            if (!rd.recess && rd.slot == slot) return rd.label;
        }
        return QString::number(slot);
    };

    if (plan.hasConflict) {
        QStringList details;
        for (const ScheduleModel::Conflict& c : plan.conflicts) {
            details << QString("%1  ·  %2, %3  ·  %4 (%5)")
                           .arg(c.other.name,
                                days.value(c.day - 1, QString::number(c.day)),
                                slotLabel(c.slot),
                                c.block.materia,
                                c.reason);
        }
        QString intro = QString(
            "Mover \"%1\" a %2, %3. Esa franja ya está ocupada en otro horario; "
            "si continúa se intercambiarán las clases en todos los horarios.")
            .arg(plan.moved.materia,
                 days.value(toDay - 1, QString::number(toDay)),
                 slotLabel(toSlot));
        if (largo > 1)
            intro += QString("\nLa clase ocupa %1 franjas seguidas.").arg(largo);
        if (plan.rotation)
            intro += "\nEl destino solapa a la propia clase: se desplazará y las clases "
                     "de en medio se recolocarán en las franjas que queden libres.";

        if (!askSwapConflict(this, "Conflicto de horario", intro, details))
            return;   // Cancelar
    }

    empujarDeshacer();
    ScheduleModel::applyMove(m_data, self, plan, plan.hasConflict);
    ScheduleEditing::reconstruirDocentes(m_data);
    m_conflictosDirty = true;
    rebuildGrid();
    onScheduleChanged();
    emitModified();
    actualizarBarraEdicion();
    persistir();
}

// ─────────────────────────────────────────────────────────────────────────────
// Estilos
// ─────────────────────────────────────────────────────────────────────────────

void ScheduleGridDialog::applyStyles()
{
    const Palette p = current();

    QString qss = QString(
        "QDialog { background-color: @BG@; border: none; }"
        "#Header, #GridHost, #NavHost, #LegendItem, #YearNav { background: transparent; }"
        "#LegendScroll, #LegendHost { background: transparent; border: none; }"

        "#Eyebrow { color: @ACCENT@; font-size: 11px; font-weight: 700; letter-spacing: 2px; background: transparent; border: none; }"
        "#Title { color: @TEXT@; font-size: 24px; font-weight: 800; background: transparent; border: none; }"
        "#Subtitle { color: @MUTED@; font-size: 13px; background: transparent; border: none; }"

        "#GhostBtn { background-color: @SURFACE@; color: @MUTED@; border: 1px solid @BORDER@;"
        "  border-radius: 10px; padding: 8px 16px; font-size: 13px; font-weight: 600; }"
        "#GhostBtn:hover { color: @TEXT@; background-color: @SURF2@; border-color: @BORDERSTRONG@; }"
        "#GhostBtn:pressed { background-color: @SURF3@; }"
        "#GhostBtn:disabled { color: @SUBTLE@; background-color: @SURF2@; border-color: @BORDER@; }"

        "#ScheduleCard, #NavCard, #LegendCard { background-color: @SURFACE@; border: 1px solid @BORDER@; border-radius: 18px; }"
        "#NavTitle, #LegendTitle { color: @SUBTLE@; font-size: 10px; font-weight: 700; letter-spacing: 1.5px; background: transparent; border: none; }"
        "#LegendText { color: @MUTED@; font-size: 12px; background: transparent; border: none; }"

        "#NavBtn { background: transparent; color: @MUTED@; border: 1px solid transparent;"
        "  border-radius: 10px; padding: 9px 14px; font-size: 13px; font-weight: 600; text-align: left; }"
        "#NavBtn:hover { background-color: @SURF2@; color: @TEXT@; }"
        "#NavBtn:checked { color: #FFFFFF; font-weight: 700; border: 1px solid @ACCENTSTRONG@;"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @ACCENT@, stop:1 @ACCENTSTRONG@); }"

        "#Pill { background-color: @SURF2@; color: @MUTED@; border: 1px solid @BORDER@;"
        "  border-radius: 10px; padding: 8px 16px; font-size: 13px; font-weight: 600; }"
        "#Pill:hover { background-color: @SURF3@; color: @TEXT@; }"
        "#Pill:checked { color: #FFFFFF; font-weight: 700; border: 1px solid @ACCENTSTRONG@;"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @ACCENT@, stop:1 @ACCENTSTRONG@); }"

        "#SecBtn { background: transparent; color: @MUTED@; border: 1px solid transparent;"
        "  border-radius: 10px; padding: 9px 12px; font-size: 13px; font-weight: 600; }"
        "#SecBtn:hover { background-color: @SURF2@; color: @TEXT@; }"
        "#SecBtn:checked { color: #FFFFFF; font-weight: 700; border: 1px solid @ACCENTSTRONG@;"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @ACCENT@, stop:1 @ACCENTSTRONG@); }"

        "#EditPrimaryBtn { background-color: @ACCENT@; color: #FFFFFF; border: none;"
        "  border-radius: 9px; padding: 7px 14px; font-size: 13px; font-weight: 700; }"
        "#EditPrimaryBtn:hover { background-color: @ACCENTSTRONG@; }"
        "#EditGhostBtn { background-color: @SURFACE@; color: @MUTED@; border: 1px solid @BORDER@;"
        "  border-radius: 9px; padding: 7px 12px; font-size: 13px; font-weight: 600; }"
        "#EditGhostBtn:hover { color: @TEXT@; background-color: @SURF2@; border-color: @BORDERSTRONG@; }"
        "#EditGhostBtn:disabled { color: @SUBTLE@; background-color: @SURF2@; border-color: @BORDER@; }"
        "#EditSaveBtn { background-color: @SUCCESS@; color: #FFFFFF; border: none;"
        "  border-radius: 9px; padding: 7px 14px; font-size: 13px; font-weight: 700; }"
        "#EditSaveBtn:disabled { color: @SUBTLE@; background-color: @SURF2@; border: 1px solid @BORDER@; }"
        "#EditStatus, #EditSelection { background: transparent; }"
        "#EditCloseBtn { background-color: @SURFACE@; color: @MUTED@; border: 1px solid @BORDER@;"
        "  border-radius: 9px; padding: 7px 12px; font-size: 13px; font-weight: 600; }"
        "#EditCloseBtn:hover { color: @TEXT@; background-color: @SURF2@; border-color: @BORDERSTRONG@; }"
        "#ConflictosPanel { background-color: @SURF2@; border: 1px solid @BORDER@; border-radius: 8px; }"
        "#ConflictosList { background: transparent; border: none; }"

        "#GridScroll, #NavScroll { background: transparent; border: none; }"

        "QScrollBar:vertical { background: transparent; width: 10px; margin: 4px; }"
        "QScrollBar::handle:vertical { background: @BORDERSTRONG@; border-radius: 5px; min-height: 40px; }"
        "QScrollBar::handle:vertical:hover { background: @SUBTLE@; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        "QScrollBar:horizontal { background: transparent; height: 10px; margin: 4px; }"
        "QScrollBar::handle:horizontal { background: @BORDERSTRONG@; border-radius: 5px; min-width: 40px; }"
        "QScrollBar::handle:horizontal:hover { background: @SUBTLE@; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }"
    );

    qss.replace("@BG@", p.bg);
    qss.replace("@SURFACE@", p.surface);
    qss.replace("@SURF2@", p.surface2);
    qss.replace("@SURF3@", p.surface3);
    qss.replace("@BORDERSTRONG@", p.borderStrong);
    qss.replace("@BORDER@", p.border);
    qss.replace("@TEXT@", p.text);
    qss.replace("@MUTED@", p.textMuted);
    qss.replace("@SUBTLE@", p.textSubtle);
    qss.replace("@ACCENTSTRONG@", p.accentStrong);
    qss.replace("@ACCENT@", p.accent);
    qss.replace("@SUCCESS@", p.success);

    setStyleSheet(qss);
}

void ScheduleGridDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    if (!m_entranceDone) {
        m_entranceDone = true;
        setWindowOpacity(0.0);
        auto* anim = new QPropertyAnimation(this, "windowOpacity", this);
        anim->setDuration(220);
        anim->setStartValue(0.0);
        anim->setEndValue(1.0);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }
    // Con la ventana ya visible se conoce el tamaño del área de la rejilla.
    scheduleSizeRebuild();
}
