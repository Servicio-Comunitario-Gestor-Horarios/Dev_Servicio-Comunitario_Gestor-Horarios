#include "widgets/selector_materias.hpp"

#include <QAbstractItemView>
#include <QColor>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QRegularExpression>
#include <QStyle>
#include <QVariant>
#include <QVBoxLayout>

#include <algorithm>

#include "dialogs/schedule_theme.hpp"

namespace {

/// Texto sin acentos y en minúsculas para el filtro del diálogo.
QString normalizarBusqueda(const QString& texto)
{
    QString normalizado = texto.normalized(QString::NormalizationForm_D);
    normalizado.remove(QRegularExpression(QStringLiteral("[\\x{0300}-\\x{036F}]")));
    return normalizado.toCaseFolded().trimmed();
}

/// Separa una etiqueta «Materia — plan» en sus dos partes.
QPair<QString, QString> partirEtiqueta(const QString& etiqueta)
{
    const int separador = etiqueta.lastIndexOf(QStringLiteral(" — "));
    if (separador < 0)
        return {etiqueta, QString()};
    return {etiqueta.left(separador),
            etiqueta.mid(separador + 3).trimmed()};
}

} // namespace

// ─────────────────────────────────────────────────────────────────────────
// Botón de celda
// ─────────────────────────────────────────────────────────────────────────

BotonMateriasSuplentes::BotonMateriasSuplentes(QWidget* parent)
    : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    refrescarTexto();
    connect(this, &QPushButton::clicked, this, &BotonMateriasSuplentes::abrirSelector);
}

void BotonMateriasSuplentes::setDisponibles(const QStringList& materias)
{
    m_disponibles = materias;
}

void BotonMateriasSuplentes::setSeleccion(const QStringList& materias)
{
    m_seleccion = materias;
    refrescarTexto();
}

void BotonMateriasSuplentes::abrirSelector()
{
    SelectorMateriasDialog dialogo(m_disponibles, m_seleccion, this, QString(), QString(),
                                   m_docente);
    if (dialogo.exec() != QDialog::Accepted)
        return;
    const QStringList elegidas = dialogo.seleccionadas();
    if (elegidas == m_seleccion)
        return;
    setSeleccion(elegidas);
    emit seleccionCambiada(m_seleccion);
}

void BotonMateriasSuplentes::refrescarTexto()
{
    if (m_seleccion.isEmpty())
        setText(QStringLiteral("Elegir materias…"));
    else if (m_seleccion.size() <= 2)
        setText(m_seleccion.join(QStringLiteral(", ")));
    else
        setText(QStringLiteral("%1 materias").arg(m_seleccion.size()));

    setToolTip(m_seleccion.isEmpty() ? QStringLiteral("Sin materias suplentes")
                                     : m_seleccion.join(QStringLiteral("\n")));
}

// ─────────────────────────────────────────────────────────────────────────
// Diálogo con la rejilla de materias
// ─────────────────────────────────────────────────────────────────────────

SelectorMateriasDialog::SelectorMateriasDialog(const QStringList& disponibles,
                                               const QStringList& seleccionadas,
                                               QWidget* parent,
                                               const QString& titulo,
                                               const QString& ayuda,
                                               const QString& docente)
    : QDialog(parent)
{
    const ScheduleTheme::Palette p = ScheduleTheme::current();

    setWindowTitle(titulo.isEmpty() ? QStringLiteral("Materias suplentes") : titulo);
    setModal(true);
    resize(780, 580);
    setMinimumSize(560, 440);

    auto* raiz = new QVBoxLayout(this);
    raiz->setContentsMargins(0, 0, 0, 0);
    raiz->setSpacing(0);

    auto* tarjeta = new QFrame(this);
    tarjeta->setObjectName(QStringLiteral("selCard"));
    auto* cuerpo = new QVBoxLayout(tarjeta);
    cuerpo->setContentsMargins(24, 20, 24, 20);
    cuerpo->setSpacing(10);

    auto* tituloLabel = new QLabel(titulo.isEmpty() ? QStringLiteral("Materias suplentes")
                                                    : titulo,
                                   tarjeta);
    tituloLabel->setObjectName(QStringLiteral("selTitulo"));
    cuerpo->addWidget(tituloLabel);

    if (!docente.trimmed().isEmpty()) {
        auto* docenteLabel =
            new QLabel(QStringLiteral("Docente: %1").arg(docente.trimmed()), tarjeta);
        docenteLabel->setObjectName(QStringLiteral("selDocente"));
        docenteLabel->setWordWrap(true);
        cuerpo->addWidget(docenteLabel);
    }

    auto* ayudaLabel = new QLabel(
        ayuda.isEmpty()
            ? QStringLiteral("Marca las materias que este docente puede cubrir como suplente. "
                             "Las asignadas se muestran en la columna «Materias asignadas».")
            : ayuda,
        tarjeta);
    ayudaLabel->setObjectName(QStringLiteral("selAyuda"));
    ayudaLabel->setWordWrap(true);
    cuerpo->addWidget(ayudaLabel);

    m_buscar = new QLineEdit(tarjeta);
    m_buscar->setObjectName(QStringLiteral("selBuscar"));
    m_buscar->setPlaceholderText(QStringLiteral("Filtrar por materia o plan…"));
    m_buscar->setClearButtonEnabled(true);
    cuerpo->addWidget(m_buscar);

    m_lista = new QListWidget(tarjeta);
    m_lista->setObjectName(QStringLiteral("selLista"));
    m_lista->setSelectionMode(QAbstractItemView::NoSelection);
    m_lista->setWordWrap(true);
    m_lista->setAlternatingRowColors(false);
    cuerpo->addWidget(m_lista, 1);

    auto* contador = new QLabel(tarjeta);
    contador->setObjectName(QStringLiteral("selContador"));
    cuerpo->addWidget(contador);

    struct Grupo {
        QListWidgetItem* cabecera = nullptr;
        QVector<QListWidgetItem*> hijos;
    };
    QVector<Grupo> grupos;

    if (disponibles.isEmpty()) {
        auto* vacio = new QListWidgetItem(
            QStringLiteral("No hay materias registradas en la base de datos."), m_lista);
        vacio->setFlags(Qt::NoItemFlags);
        vacio->setForeground(QColor(p.textMuted));
    } else {
        QStringList planes;
        QMap<QString, QStringList> porPlan;
        for (const QString& etiqueta : disponibles) {
            const QString plan = partirEtiqueta(etiqueta).second;
            if (!planes.contains(plan))
                planes << plan;
            porPlan[plan] << etiqueta;
        }

        std::sort(planes.begin(), planes.end(), [](const QString& a, const QString& b) {
            if (a.isEmpty())
                return false;
            if (b.isEmpty())
                return true;
            return a < b;
        });

        for (const QString& plan : planes) {
            auto* cabecera = new QListWidgetItem(
                plan.isEmpty() ? QStringLiteral("Sin plan")
                               : QStringLiteral("Plan %1").arg(plan),
                m_lista);
            cabecera->setFlags(Qt::NoItemFlags);
            QFont fuente = cabecera->font();
            fuente.setBold(true);
            cabecera->setFont(fuente);
            cabecera->setBackground(QColor(p.surface2));
            cabecera->setForeground(QColor(p.textMuted));

            Grupo grupo;
            grupo.cabecera = cabecera;
            for (const QString& etiqueta : porPlan.value(plan)) {
                const QString nombre = partirEtiqueta(etiqueta).first;
                auto* item = new QListWidgetItem(nombre, m_lista);
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable
                               | Qt::ItemIsUserCheckable);
                item->setData(Qt::UserRole, etiqueta);
                item->setToolTip(etiqueta);
                item->setCheckState(seleccionadas.contains(etiqueta) ? Qt::Checked
                                                                     : Qt::Unchecked);
                grupo.hijos << item;
            }
            grupos << grupo;
        }
    }

    const auto contarTotal = [this]() {
        int total = 0;
        for (int i = 0; i < m_lista->count(); ++i) {
            if (m_lista->item(i)->data(Qt::UserRole).isValid())
                ++total;
        }
        return total;
    };

    const auto actualizarContador = [this, contador, contarTotal]() {
        contador->setText(QStringLiteral("%1 de %2 seleccionadas")
                              .arg(this->seleccionadas().size())
                              .arg(contarTotal()));
    };
    connect(m_lista, &QListWidget::itemChanged, this,
            [actualizarContador](QListWidgetItem* item) {
                if (item && item->data(Qt::UserRole).isValid())
                    actualizarContador();
            });
    actualizarContador();

    connect(m_buscar, &QLineEdit::textChanged, this, [grupos](const QString& texto) {
        const QString buscado = normalizarBusqueda(texto);
        for (const Grupo& grupo : grupos) {
            bool algunoVisible = false;
            for (QListWidgetItem* item : grupo.hijos) {
                const bool visible = buscado.isEmpty()
                    || normalizarBusqueda(item->text()).contains(buscado)
                    || normalizarBusqueda(grupo.cabecera->text()).contains(buscado)
                    || normalizarBusqueda(item->data(Qt::UserRole).toString())
                           .contains(buscado);
                item->setHidden(!visible);
                algunoVisible = algunoVisible || visible;
            }
            grupo.cabecera->setHidden(!algunoVisible);
        }
    });

    auto* pie = new QHBoxLayout();
    pie->setSpacing(10);
    auto* limpiar = new QPushButton(QStringLiteral("Limpiar"), tarjeta);
    limpiar->setObjectName(QStringLiteral("selLimpiar"));
    limpiar->setCursor(Qt::PointingHandCursor);
    limpiar->setMinimumHeight(36);
    limpiar->setAutoDefault(false);
    auto* cancelar = new QPushButton(QStringLiteral("Cancelar"), tarjeta);
    cancelar->setObjectName(QStringLiteral("selCancelar"));
    cancelar->setCursor(Qt::PointingHandCursor);
    cancelar->setMinimumHeight(36);
    cancelar->setAutoDefault(false);
    auto* aceptar = new QPushButton(QStringLiteral("Aceptar"), tarjeta);
    aceptar->setObjectName(QStringLiteral("selAceptar"));
    aceptar->setCursor(Qt::PointingHandCursor);
    aceptar->setMinimumHeight(36);
    aceptar->setDefault(true);
    pie->addWidget(limpiar);
    pie->addStretch(1);
    pie->addWidget(cancelar);
    pie->addWidget(aceptar);
    cuerpo->addLayout(pie);

    raiz->addWidget(tarjeta);

    connect(limpiar, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_lista->count(); ++i) {
            QListWidgetItem* item = m_lista->item(i);
            if (item->data(Qt::UserRole).isValid())
                item->setCheckState(Qt::Unchecked);
        }
    });
    connect(cancelar, &QPushButton::clicked, this, &QDialog::reject);
    connect(aceptar, &QPushButton::clicked, this, &QDialog::accept);

    setStyleSheet(QString(
        "#selCard { background:%1; border:1px solid %2; border-radius:14px; }"
        "#selTitulo { font-size:17px; font-weight:700; color:%3; }"
        "#selDocente { font-size:13px; font-weight:600; color:%3; }"
        "#selAyuda { font-size:12px; color:%4; }"
        "#selContador { font-size:12px; color:%4; }"
        "#selBuscar { background:%5; color:%3; border:1px solid %2; border-radius:8px;"
        "  padding:7px 10px; }"
        "#selLista { background:%1; color:%3; border:1px solid %2; border-radius:10px;"
        "  padding:6px; }"
        "#selLista::item { padding:7px 6px; border-radius:6px; }"
        "#selLista::item:hover { background:%5; }"
        "#selLimpiar, #selCancelar {"
        "  min-width:96px; padding:6px 16px; border-radius:9px;"
        "  border:1px solid %2; background:%5; color:%3; font-weight:600;"
        "}"
        "#selLimpiar:hover, #selCancelar:hover { background:%7; }"
        "#selAceptar {"
        "  min-width:110px; padding:6px 18px; border-radius:9px; border:none;"
        "  background:%6; color:#FFFFFF; font-weight:700;"
        "}"
        "#selAceptar:hover { background:%8; }")
                      .arg(p.surface, p.border, p.text, p.textMuted, p.surface2, p.accent,
                           p.surface3, p.accentStrong));
}

QStringList SelectorMateriasDialog::seleccionadas() const
{
    QStringList marcadas;
    if (!m_lista)
        return marcadas;
    for (int i = 0; i < m_lista->count(); ++i) {
        const QListWidgetItem* item = m_lista->item(i);
        const QVariant etiqueta = item->data(Qt::UserRole);
        if (etiqueta.isValid() && item->checkState() == Qt::Checked)
            marcadas << etiqueta.toString();
    }
    return marcadas;
}