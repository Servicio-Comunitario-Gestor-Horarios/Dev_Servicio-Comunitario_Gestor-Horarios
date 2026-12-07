#pragma once

/**
 * @file schedule_block_dialog.hpp
 * @brief Editor de una clase del horario visual.
 *
 * Permite cambiar materia, docente y aula de una clase existente, o agregar
 * una nueva eligiendo sección, día, franja y duración. Valida en vivo contra
 * el documento y los catálogos de la base; los conflictos sobreescribibles se
 * muestran y se confirman al guardar.
 */

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>

#include "dialogs/schedule_editing.hpp"
#include "dialogs/schedule_theme.hpp"

class ScheduleBlockDialog : public QDialog
{
public:
    ScheduleBlockDialog(const QJsonObject& root,
                        const ScheduleModel::Ref& origen,
                        const ScheduleModel::Block& antes, int dia, int franja,
                        bool esNuevo,
                        const ScheduleEditing::Catalogos& catalogos,
                        QWidget* parent = nullptr)
        : QDialog(parent)
        , m_root(root)
        , m_origen(origen)
        , m_antes(antes)
        , m_dia(dia)
        , m_franja(franja)
        , m_largo(qMax(1, ScheduleModel::largoDeTramoEn(
                            ScheduleModel::scheduleOf(root, origen),
                            ScheduleModel::rowsFor(root, origen), dia, franja)))
        , m_esNuevo(esNuevo)
        , m_catalogos(catalogos)
    {
        setWindowTitle(esNuevo ? QStringLiteral("Agregar clase")
                               : QStringLiteral("Editar clase"));
        setMinimumWidth(560);

        if (!esNuevo)
            m_seccionFija = ScheduleEditing::seccionDe(origen, antes);
        else if (origen.kind == ScheduleModel::OwnerKind::Section)
            m_seccionFija = origen.name;

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();

        if (!esNuevo) {
            auto* resumen = new QLabel(
                QStringLiteral("Editando «%1» · %2 · %3, %4")
                    .arg(m_antes.materia, m_seccionFija,
                         ScheduleEditing::nombreDia(m_dia),
                         ScheduleEditing::etiquetaDeFranja(root, origen, m_franja)),
                this);
            resumen->setObjectName(QStringLiteral("ScheduleBlockSummary"));
            resumen->setWordWrap(true);
            layout->addWidget(resumen);
        }

        m_seccion = new QComboBox(this);
        m_seccion->setObjectName(QStringLiteral("ScheduleBlockSection"));
        m_materia = new QComboBox(this);
        m_materia->setObjectName(QStringLiteral("ScheduleBlockSubject"));
        m_docente = new QComboBox(this);
        m_docente->setObjectName(QStringLiteral("ScheduleBlockTeacher"));
        m_aula = new QComboBox(this);
        m_aula->setObjectName(QStringLiteral("ScheduleBlockRoom"));
        m_diaCombo = new QComboBox(this);
        m_diaCombo->setObjectName(QStringLiteral("ScheduleBlockDay"));
        m_franjaCombo = new QComboBox(this);
        m_franjaCombo->setObjectName(QStringLiteral("ScheduleBlockSlot"));
        m_duracion = new QSpinBox(this);
        m_duracion->setObjectName(QStringLiteral("ScheduleBlockDuration"));
        m_duracion->setRange(1, 2);
        m_duracion->setSuffix(QStringLiteral(" franja(s)"));

        cargarSecciones();
        cargarMaterias();
        cargarDocentes();
        cargarAulas();
        cargarDias();
        repoblarFranjas();

        if (!esNuevo) {
            m_seccion->setCurrentText(m_seccionFija);
            m_seccion->setEnabled(false);
            m_diaCombo->setEnabled(false);
            m_franjaCombo->setEnabled(false);
            m_duracion->setValue(m_largo);
            m_duracion->setEnabled(false);
        } else {
            m_duracion->setValue(1);
        }

        form->addRow(QStringLiteral("Curso / sección"), m_seccion);
        form->addRow(QStringLiteral("Materia"), m_materia);
        form->addRow(QStringLiteral("Docente"), m_docente);
        form->addRow(QStringLiteral("Aula"), m_aula);
        form->addRow(QStringLiteral("Día"), m_diaCombo);
        form->addRow(QStringLiteral("Franja"), m_franjaCombo);
        form->addRow(QStringLiteral("Duración"), m_duracion);
        if (!esNuevo) {
            // Al editar, la ubicación ya está fijada: no se muestra para evitar
            // que parezca editable.
            form->setRowVisible(m_seccion, false);
            form->setRowVisible(m_diaCombo, false);
            form->setRowVisible(m_franjaCombo, false);
        }
        layout->addLayout(form);

        m_estadoFrame = new QFrame(this);
        m_estadoFrame->setObjectName(QStringLiteral("ScheduleBlockStatus"));
        auto* estadoLayout = new QVBoxLayout(m_estadoFrame);
        estadoLayout->setContentsMargins(12, 10, 12, 10);
        estadoLayout->setSpacing(4);
        m_estadoTitulo = new QLabel(m_estadoFrame);
        m_estadoTitulo->setObjectName(QStringLiteral("ScheduleBlockStatusTitle"));
        m_estadoProblemas = new QLabel(m_estadoFrame);
        m_estadoProblemas->setObjectName(QStringLiteral("ScheduleBlockStatusText"));
        m_estadoProblemas->setWordWrap(true);
        m_estadoProblemas->setTextFormat(Qt::RichText);
        estadoLayout->addWidget(m_estadoTitulo);
        estadoLayout->addWidget(m_estadoProblemas);
        layout->addWidget(m_estadoFrame);

        auto* botonesLayout = new QHBoxLayout();
        m_btnEliminar = new QPushButton(QStringLiteral("Eliminar clase"), this);
        m_btnEliminar->setObjectName(QStringLiteral("ScheduleBlockDelete"));
        m_btnEliminar->setVisible(!esNuevo);
        botonesLayout->addWidget(m_btnEliminar);
        botonesLayout->addStretch();

        m_botones = new QDialogButtonBox(QDialogButtonBox::Ok
                                             | QDialogButtonBox::Cancel,
                                         this);
        m_botones->setObjectName(QStringLiteral("ScheduleBlockButtons"));
        m_botones->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Guardar"));
        m_botones->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
        botonesLayout->addWidget(m_botones);
        layout->addLayout(botonesLayout);

        connect(m_seccion, &QComboBox::currentTextChanged, this,
                [this](const QString&) {
                    repoblarFranjas();
                    actualizarEstado();
                });
        connect(m_materia, &QComboBox::currentTextChanged, this,
                [this](const QString&) { actualizarEstado(); });
        connect(m_docente, &QComboBox::currentTextChanged, this,
                [this](const QString&) { actualizarEstado(); });
        connect(m_aula, &QComboBox::currentTextChanged, this,
                [this](const QString&) { actualizarEstado(); });
        connect(m_diaCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                [this](int) { actualizarEstado(); });
        connect(m_franjaCombo, qOverload<int>(&QComboBox::currentIndexChanged),
                this, [this](int) { actualizarEstado(); });
        connect(m_duracion, qOverload<int>(&QSpinBox::valueChanged), this,
                [this](int) { actualizarEstado(); });
        connect(m_btnEliminar, &QPushButton::clicked, this,
                &ScheduleBlockDialog::eliminar);
        connect(m_botones, &QDialogButtonBox::accepted, this,
                &ScheduleBlockDialog::guardar);
        connect(m_botones, &QDialogButtonBox::rejected, this, &QDialog::reject);

        actualizarEstado();
    }

    ScheduleEditing::Plan plan() const { return m_plan; }

private:
    QString seccionActual() const
    {
        if (!m_seccion->isEnabled() && !m_seccionFija.isEmpty())
            return m_seccionFija;
        return m_seccion->currentText();
    }

    int diaActual() const
    {
        const int valor = m_diaCombo->currentData().toInt();
        return valor > 0 ? valor : m_dia;
    }

    int franjaActual() const
    {
        if (m_franjaCombo->currentIndex() < 0)
            return m_franja;
        return m_franjaCombo->currentData().toInt();
    }

    ScheduleModel::Block bloqueActual() const
    {
        ScheduleModel::Block b;
        b.materia = m_materia->currentText().trimmed();
        b.profesor = m_docente->currentText().trimmed();
        b.aula = m_aula->currentText().trimmed();
        return b;
    }

    void cargarSecciones()
    {
        const QJsonArray years = m_root.value(QStringLiteral("years")).toArray();
        for (const QJsonValue& y : years) {
            const QJsonArray secciones =
                y.toObject().value(QStringLiteral("sections")).toArray();
            for (const QJsonValue& s : secciones) {
                const QString nombre =
                    s.toObject().value(QStringLiteral("name")).toString();
                if (!nombre.isEmpty() && m_seccion->findText(nombre) < 0)
                    m_seccion->addItem(nombre);
            }
        }
        if (!m_seccionFija.isEmpty() && m_seccion->findText(m_seccionFija) < 0)
            m_seccion->addItem(m_seccionFija);
        if (!m_seccionFija.isEmpty())
            m_seccion->setCurrentText(m_seccionFija);
    }

    void cargarMaterias()
    {
        QStringList nombres;
        for (const ScheduleEditing::MateriaCatalogo& m : m_catalogos.materias)
            nombres << m.nombre;
        if (nombres.isEmpty()) {
            for (const ScheduleModel::Ref& r : ScheduleModel::allRefs(m_root)) {
                const QJsonObject sched = ScheduleModel::scheduleOf(m_root, r);
                for (auto it = sched.constBegin(); it != sched.constEnd(); ++it) {
                    const QJsonObject dia = it.value().toObject();
                    for (auto jt = dia.constBegin(); jt != dia.constEnd(); ++jt) {
                        const QString m = ScheduleModel::parseBlock(jt.value()).materia;
                        if (!m.isEmpty() && !nombres.contains(m)) nombres << m;
                    }
                }
            }
        }
        if (!m_antes.materia.isEmpty() && !nombres.contains(m_antes.materia))
            nombres << m_antes.materia;
        nombres.sort(Qt::CaseInsensitive);
        m_materia->addItems(nombres);
        if (!m_antes.materia.isEmpty())
            m_materia->setCurrentText(m_antes.materia);
    }

    void cargarDocentes()
    {
        QStringList nombres;
        for (const ScheduleEditing::DocenteCatalogo& d : m_catalogos.docentes)
            nombres << d.nombre;
        if (nombres.isEmpty()) {
            for (const QJsonValue& v : m_root.value(QStringLiteral("teachers")).toArray()) {
                const QString n = v.toObject().value(QStringLiteral("name")).toString();
                if (!n.isEmpty()) nombres << n;
            }
        }
        if (!m_antes.profesor.isEmpty() && !nombres.contains(m_antes.profesor))
            nombres << m_antes.profesor;
        nombres.sort(Qt::CaseInsensitive);
        m_docente->addItems(nombres);
        if (!m_antes.profesor.isEmpty())
            m_docente->setCurrentText(m_antes.profesor);
    }

    void cargarAulas()
    {
        QStringList nombres;
        for (const ScheduleEditing::AulaCatalogo& a : m_catalogos.aulas)
            nombres << a.nombre;
        if (nombres.isEmpty()) {
            for (const ScheduleModel::Ref& r : ScheduleModel::allRefs(m_root)) {
                const QJsonObject sched = ScheduleModel::scheduleOf(m_root, r);
                for (auto it = sched.constBegin(); it != sched.constEnd(); ++it) {
                    const QJsonObject dia = it.value().toObject();
                    for (auto jt = dia.constBegin(); jt != dia.constEnd(); ++jt) {
                        const QString a = ScheduleModel::parseBlock(jt.value()).aula;
                        if (!a.isEmpty() && !nombres.contains(a)) nombres << a;
                    }
                }
            }
        }
        if (!m_antes.aula.isEmpty() && !nombres.contains(m_antes.aula))
            nombres << m_antes.aula;
        nombres.sort(Qt::CaseInsensitive);
        m_aula->addItems(nombres);
        if (!m_antes.aula.isEmpty())
            m_aula->setCurrentText(m_antes.aula);
    }

    void cargarDias()
    {
        const ScheduleModel::GridSpec grid = ScheduleModel::parseGrid(m_root);
        const int numDias = grid.valida ? qBound(1, grid.numDias, 6) : 5;
        const QStringList nombres = ScheduleModel::dayNames();
        for (int i = 0; i < numDias; ++i)
            m_diaCombo->addItem(nombres.value(i), i + 1);

        const int seleccion = m_dia > 0 ? m_dia : 1;
        const int indice = m_diaCombo->findData(seleccion);
        if (indice >= 0)
            m_diaCombo->setCurrentIndex(indice);
    }

    void repoblarFranjas()
    {
        const int seleccion = m_franja;
        m_franjaCombo->blockSignals(true);
        m_franjaCombo->clear();

        const ScheduleModel::Ref ref =
            ScheduleEditing::refSeccion(m_root, seccionActual());
        if (ref.sectionIndex >= 0) {
            const QVector<ScheduleModel::RowDef> rows =
                ScheduleModel::rowsFor(m_root, ref);
            for (const ScheduleModel::RowDef& row : rows)
                if (!row.recess)
                    m_franjaCombo->addItem(row.label, row.slot);
        }

        const int indice = m_franjaCombo->findData(seleccion);
        if (indice >= 0)
            m_franjaCombo->setCurrentIndex(indice);
        else if (m_franjaCombo->count() > 0)
            m_franjaCombo->setCurrentIndex(0);

        m_franjaCombo->blockSignals(false);
    }

    void actualizarEstado()
    {
        ScheduleEditing::Plan plan;
        plan.tipo = m_esNuevo ? ScheduleEditing::TipoEdicion::Agregar
                              : ScheduleEditing::TipoEdicion::Editar;
        plan.seccion = seccionActual();
        plan.antes = m_antes;
        plan.despues = bloqueActual();
        plan.dia = diaActual();
        plan.franja = franjaActual();
        plan.largo = m_esNuevo ? m_duracion->value() : m_largo;
        plan.conflictos =
            ScheduleEditing::validar(m_root, plan, m_catalogos);
        m_plan = plan;

        const ScheduleTheme::Palette pal = ScheduleTheme::current();
        const bool bloqueantes =
            ScheduleEditing::tieneBloqueantes(m_plan.conflictos);

        QString color;
        QString titulo;
        if (bloqueantes) {
            color = pal.danger;
            titulo = QStringLiteral("No se puede guardar");
        } else if (!m_plan.conflictos.isEmpty()) {
            color = pal.warning;
            titulo = QStringLiteral("Revisar antes de guardar");
        } else {
            color = pal.success;
            titulo = QStringLiteral("Sin conflictos");
        }

        m_estadoTitulo->setText(titulo);
        m_estadoTitulo->setStyleSheet(
            QStringLiteral("font-size: 13px; font-weight: 700; color: %1;")
                .arg(color));

        QStringList mensajes;
        for (const ScheduleEditing::Conflicto& c : m_plan.conflictos)
            mensajes << QStringLiteral("• ") + c.mensaje.toHtmlEscaped();
        m_estadoProblemas->setText(mensajes.join(QStringLiteral("<br/>")));
        m_estadoProblemas->setVisible(!mensajes.isEmpty());

        m_estadoFrame->setStyleSheet(
            QStringLiteral("QFrame#ScheduleBlockStatus { background: %1; border: "
                           "1px solid %2; border-radius: 10px; } QLabel { "
                           "background: transparent; }")
                .arg(pal.surface2, color));

        if (auto* ok = m_botones->button(QDialogButtonBox::Ok))
            ok->setEnabled(!bloqueantes);
    }

    void guardar()
    {
        actualizarEstado();
        if (ScheduleEditing::tieneBloqueantes(m_plan.conflictos)) {
            QMessageBox::warning(
                this, QStringLiteral("Clase incompleta"),
                QStringLiteral("Corrige los errores señalados antes de guardar."));
            return;
        }

        if (!m_plan.conflictos.isEmpty()) {
            QStringList detalles;
            for (const ScheduleEditing::Conflicto& c : m_plan.conflictos)
                detalles << QStringLiteral("• ") + c.mensaje;
            const auto respuesta = QMessageBox::question(
                this, QStringLiteral("Conflictos de horario"),
                QStringLiteral("La clase tiene conflictos:\n\n%1\n\n"
                               "¿Guardar de todos modos?")
                    .arg(detalles.join(QStringLiteral("\n"))),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (respuesta != QMessageBox::Yes)
                return;
        }

        accept();
    }

    void eliminar()
    {
        if (m_esNuevo)
            return;
        const auto respuesta = QMessageBox::question(
            this, QStringLiteral("Eliminar clase"),
            QStringLiteral("¿Eliminar «%1» de esta sección?").arg(m_antes.materia),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (respuesta != QMessageBox::Yes)
            return;

        m_plan = ScheduleEditing::Plan{};
        m_plan.tipo = ScheduleEditing::TipoEdicion::Eliminar;
        m_plan.seccion = seccionActual();
        m_plan.antes = m_antes;
        m_plan.dia = m_dia;
        m_plan.franja = m_franja;
        m_plan.largo = m_largo;
        accept();
    }

    QJsonObject m_root;
    ScheduleModel::Ref m_origen;
    ScheduleModel::Block m_antes;
    int m_dia = 0;
    int m_franja = 0;
    int m_largo = 1;
    bool m_esNuevo = true;
    ScheduleEditing::Catalogos m_catalogos;
    ScheduleEditing::Plan m_plan;
    QString m_seccionFija;

    QComboBox* m_seccion = nullptr;
    QComboBox* m_materia = nullptr;
    QComboBox* m_docente = nullptr;
    QComboBox* m_aula = nullptr;
    QComboBox* m_diaCombo = nullptr;
    QComboBox* m_franjaCombo = nullptr;
    QSpinBox* m_duracion = nullptr;
    QFrame* m_estadoFrame = nullptr;
    QLabel* m_estadoTitulo = nullptr;
    QLabel* m_estadoProblemas = nullptr;
    QPushButton* m_btnEliminar = nullptr;
    QDialogButtonBox* m_botones = nullptr;
};
