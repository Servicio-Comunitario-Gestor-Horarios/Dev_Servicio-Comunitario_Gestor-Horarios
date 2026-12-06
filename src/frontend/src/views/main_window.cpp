/* Proyecto:       Sistema de Gestión de Horarios
 * Archivo:        [main_window.cpp]
 * Autor:          Paola Peña
 * Fecha:          10 de Julio de 2026
 * Descripción:    Implementación de la interfaz gráfica (Frontend) utilizando
 *                 C++ y Qt6 para el módulo de gestión de docentes. Incluye el
 *                 diseño de la vista principal, la tabla de listado de docentes,
 *                 y el formulario de registro con validación de datos.
 */

#include "main_window.hpp"
#include "teacher_list_widget.hpp"
#include "subject_list_widget.hpp"
#include "dashboard_widget.hpp"
#include "view_placeholder.hpp"
#include "classroom_list_widget.hpp"
#include "../../../middleware/include/middleware/internalclient.h"

#include <QMenu>
#include <QAction>
#include <QApplication>
#include <QPushButton>
#include <QWidgetAction>
#include "../forms/settings_dialog.hpp"

#include "schedule_visualization_widget.hpp"
#include "schedule_generation_widget.hpp"
#include <middleware/internalclient.h>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QFrame>
#include <QJsonObject>
#include <QVariant>
#include <QSettings>
#include <QEvent>
#include <QLayout>
#include <QScreen>
#include <QTimer>

void MainWindow::setNucleoDatos(NucleoDatos* nucleo)
{
    m_nucleo = nucleo;
    // Propagar la conexión al Dashboard recuperándolo del contenedor de vistas
    if (auto dashboard = qobject_cast<DashboardWidget*>(m_contenedorVistas->widget(0))) {
        dashboard->setNucleoDatos(m_nucleo);
    }
    if (m_teacherListWidget) {
        m_teacherListWidget->setNucleoDatos(m_nucleo);
    }
    if (m_classroomListWidget) {
        m_classroomListWidget->setNucleoDatos(m_nucleo);
    }
    if (m_subjectListWidget) {
        m_subjectListWidget->setNucleoDatos(m_nucleo);
    }
    if (m_generationWidget) {
        m_generationWidget->setNucleoDatos(nucleo);
    }
    if (m_scheduleVisualizationWidget) {
        m_scheduleVisualizationWidget->setNucleoDatos(nucleo);
    }
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle("Liceo Nacional Robert Serra - Gestión");
    // Tamano inicial acotado al area disponible: 1280x720 fijos se salian por
    // los laterales en portatiles y con escalado de pantalla. El arranque real
    // muestra la ventana maximizada (ver aplicacion_frontend.cpp).
    const QRect disponible = screen() ? screen()->availableGeometry()
                                      : QRect(0, 0, 1280, 720);
    resize(qBound(640, disponible.width() - 40, 1280),
           qBound(480, disponible.height() - 40, 720));

    QWidget *centralWidget = new QWidget(this);
    centralWidget->setObjectName("FondoPrincipal");

    QHBoxLayout *mainLayout = new QHBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    setupSidebar();
    setupCentralArea();

    mainLayout->addWidget(m_sidebar);
    mainLayout->addWidget(m_rightContainer);

    setCentralWidget(centralWidget);

    // Crear cliente y pasar a los widgets
    m_client = new InternalClient(this);
    // Docentes y Aulas ya no usan IPC: leen y escriben en SQLite vía NucleoDatos.
    if (m_subjectListWidget) m_subjectListWidget->setClient(m_client);
    if (m_scheduleVisualizationWidget) m_scheduleVisualizationWidget->setClient(m_client);
    if (m_generationWidget) {
        m_generationWidget->setClient(m_client);
        if (m_scheduleVisualizationWidget) {
            m_generationWidget->setSchedulesDirectory(
                m_scheduleVisualizationWidget->schedulesDirectory());
        }
        // Al generar un horario, cargarlo en la sección de visualización y
        // llevar al usuario allí para revisarlo/editarlo.
        connect(m_generationWidget, &ScheduleGenerationWidget::horarioGenerado,
                this, [this](const QJsonObject& datos, const QString& ruta) {
                    if (m_scheduleVisualizationWidget) {
                        m_scheduleVisualizationWidget->loadSchedules(datos);
                        m_scheduleVisualizationWidget->setCurrentSchedulePath(ruta);
                    }
                    mostrarVisualizacion();
                });
    }

    // Conectar botones
    connect(m_btnInicio, &QPushButton::clicked, this, &MainWindow::mostrarInicio);
    connect(m_btnDocentes, &QPushButton::clicked, this, &MainWindow::mostrarDocentes);
    connect(m_btnAulas, &QPushButton::clicked, this, &MainWindow::mostrarAulas);
    connect(m_btnAsignaturas, &QPushButton::clicked, this, &MainWindow::mostrarAsignaturas);
    connect(m_btnGeneracion, &QPushButton::clicked, this, &MainWindow::mostrarGeneracion);
    connect(m_btnVisualizacion, &QPushButton::clicked, this, &MainWindow::mostrarVisualizacion);

    // Cargar tema guardado desde QSettings
    QSettings settings("LiceoRobertSerra", "GestorHorarios");
    bool darkMode = settings.value("darkMode", false).toBool();
    aplicarTemaGlobal(darkMode);
    mostrarInicio();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange)
        programarReajuste();
}

void MainWindow::programarReajuste()
{
    if (m_reajustePendiente)
        return;
    m_reajustePendiente = true;
    // Windows comunica el cambio de estado antes de aplicar el area cliente
    // definitiva. Reajustar en el siguiente ciclo del bucle de eventos evita
    // que algunos paneles conserven el tamano anterior hasta restaurar y
    // volver a maximizar.
    QTimer::singleShot(0, this, [this]() {
        m_reajustePendiente = false;
        reajustarDisposicion();
    });
}

void MainWindow::reajustarDisposicion()
{
    if (QWidget* central = centralWidget()) {
        if (QLayout* lay = central->layout())
            lay->activate();
    }

    if (m_contenedorVistas) {
        if (QLayout* lay = m_contenedorVistas->layout())
            lay->activate();
        if (QWidget* actual = m_contenedorVistas->currentWidget()) {
            if (QLayout* lay = actual->layout())
                lay->activate();
            actual->updateGeometry();
        }
        m_contenedorVistas->updateGeometry();
    }

    update();
}

void MainWindow::setupSidebar() {
    m_sidebar = new QFrame(this);
    m_sidebar->setObjectName("Sidebar");
    m_sidebar->setFixedWidth(250);

    QVBoxLayout *sidebarLayout = new QVBoxLayout(m_sidebar);
    sidebarLayout->setAlignment(Qt::AlignTop);
    sidebarLayout->setContentsMargins(0, 20, 0, 20);

    QLabel *logoLabel = new QLabel("Liceo Nacional\nRobert Serra", m_sidebar);
    logoLabel->setObjectName("LogoLiceo");
    logoLabel->setStyleSheet("font-weight: bold; font-size: 16px; border: none; background: transparent; margin-left: 20px;");

    m_btnInicio = new QPushButton("🏠 Inicio", m_sidebar);
    m_btnDocentes = new QPushButton("🎓 Docentes", m_sidebar);
    m_btnAulas = new QPushButton("🏫 Aulas", m_sidebar);
    m_btnAsignaturas = new QPushButton("📚 Asignaturas", m_sidebar);
    m_btnGeneracion = new QPushButton("📅 Generación de horario", m_sidebar);
    m_btnVisualizacion = new QPushButton("👁️ Visualización de horario", m_sidebar);

    QList<QPushButton*> botones = {m_btnInicio, m_btnDocentes, m_btnAulas, m_btnAsignaturas, m_btnGeneracion, m_btnVisualizacion};
    for (auto btn : botones) {
        btn->setCursor(Qt::PointingHandCursor);
    }

    QLabel *tituloAcademico = new QLabel("ACADÉMICO", m_sidebar);
    tituloAcademico->setObjectName("TituloAcademico");
    tituloAcademico->setStyleSheet("font-size: 11px; font-weight: bold; border: none; background: transparent; margin-left: 20px; margin-top: 15px;");

    QLabel *tituloHorarios = new QLabel("HORARIOS", m_sidebar);
    tituloHorarios->setObjectName("TituloHorarios");
    tituloHorarios->setStyleSheet("font-size: 11px; font-weight: bold; border: none; background: transparent; margin-left: 20px; margin-top: 15px;");

    sidebarLayout->addWidget(logoLabel);
    sidebarLayout->addSpacing(20);
    sidebarLayout->addWidget(m_btnInicio);
    sidebarLayout->addWidget(tituloAcademico);
    sidebarLayout->addWidget(m_btnDocentes);
    sidebarLayout->addWidget(m_btnAulas);
    sidebarLayout->addWidget(m_btnAsignaturas);
    sidebarLayout->addWidget(tituloHorarios);
    sidebarLayout->addWidget(m_btnGeneracion);
    sidebarLayout->addWidget(m_btnVisualizacion);
}

void MainWindow::setupCentralArea() {
    m_rightContainer = new QWidget(this);
    m_rightContainer->setObjectName("RightContainer");

    QVBoxLayout *rightLayout = new QVBoxLayout(m_rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    QFrame *topHeader = new QFrame(this);
    topHeader->setObjectName("TopHeader");
    topHeader->setFixedHeight(60);

    QHBoxLayout *headerLayout = new QHBoxLayout(topHeader);

    QPushButton *btnMenuRayas = new QPushButton("☰", topHeader);
    btnMenuRayas->setObjectName("MenuIcono");
    btnMenuRayas->setCursor(Qt::PointingHandCursor);
    btnMenuRayas->setStyleSheet("QPushButton { font-size: 20px; border: none; background: transparent; padding-left: 15px; }"
                                "QPushButton::menu-indicator { image: none; }");

    // El programa no usa cuentas: el menú solo ofrece Configuración (#98).
    QMenu *menuOpciones = new QMenu(this);
    QAction *accionConfig = new QAction("⚙️  Configuración", this);
    menuOpciones->addAction(accionConfig);

    btnMenuRayas->setMenu(menuOpciones);
    connect(accionConfig, &QAction::triggered, this, &MainWindow::abrirConfiguracion);

    headerLayout->addWidget(btnMenuRayas);
    headerLayout->addStretch();

    m_contenedorVistas = new QStackedWidget(this);
    m_contenedorVistas->setObjectName("ContenedorVistas");

    m_contenedorVistas->addWidget(new DashboardWidget(this));

    m_teacherListWidget = new TeacherListWidget(this);
    m_contenedorVistas->addWidget(m_teacherListWidget);

    m_classroomListWidget = new ClassroomListWidget(this);
    m_contenedorVistas->addWidget(m_classroomListWidget);

    m_subjectListWidget = new SubjectListWidget(this);
    m_contenedorVistas->addWidget(m_subjectListWidget);

    m_generationWidget = new ScheduleGenerationWidget(this);
    m_contenedorVistas->addWidget(m_generationWidget);
    m_contenedorVistas->addWidget(new ViewPlaceholder("Visualización de Horarios", this));

    // Índice 5: Visualización de horarios
    m_scheduleVisualizationWidget = new ScheduleVisualizationWidget(this);
    m_contenedorVistas->addWidget(m_scheduleVisualizationWidget);

    rightLayout->addWidget(topHeader);
    rightLayout->addWidget(m_contenedorVistas);
}

void MainWindow::configurarEstilosMenu() {
    bool isDark = qApp->property("isDarkMode").toBool();
    QString colorBase = isDark ? "#b3b3b3" : "#4b5563";
    QString estiloInactivo = QString("text-align: left; padding: 10px 20px; border: none; font-size: 14px; color: %1; background-color: transparent; border-left: 4px solid transparent;").arg(colorBase);

    m_btnInicio->setStyleSheet(estiloInactivo);
    m_btnDocentes->setStyleSheet(estiloInactivo);
    m_btnAulas->setStyleSheet(estiloInactivo);
    m_btnAsignaturas->setStyleSheet(estiloInactivo);
    m_btnGeneracion->setStyleSheet(estiloInactivo);
    m_btnVisualizacion->setStyleSheet(estiloInactivo);
}

void MainWindow::activarBoton(QPushButton* btn) {
    configurarEstilosMenu();
    bool isDark = qApp->property("isDarkMode").toBool();
    QString bg = isDark ? "#333333" : "#e8eaf6";
    QString color = isDark ? "#ffffff" : "#1a237e";

    btn->setStyleSheet(QString("text-align: left; padding: 10px 20px; font-size: 14px; font-weight: bold; background-color: %1; color: %2; border: none; border-left: 4px solid %2;").arg(bg, color));
}

void MainWindow::mostrarInicio() {
    m_contenedorVistas->setCurrentIndex(0);
    activarBoton(m_btnInicio);


    if (auto dashboard = qobject_cast<DashboardWidget*>(m_contenedorVistas->widget(0))) {
        dashboard->actualizarEstadisticas();
    }
}

void MainWindow::mostrarDocentes() {
    m_contenedorVistas->setCurrentIndex(1);
    activarBoton(m_btnDocentes);
}

void MainWindow::mostrarAulas() {
    m_contenedorVistas->setCurrentIndex(2);
    activarBoton(m_btnAulas);
}

void MainWindow::mostrarAsignaturas() {
    m_contenedorVistas->setCurrentIndex(3);
    activarBoton(m_btnAsignaturas);

    if (m_subjectListWidget) {
        m_subjectListWidget->cargarMaterias();
    }
}

void MainWindow::mostrarGeneracion() {
    // Si se dieron de alta o se borraron docentes, la tabla se pone al día al
    // entrar (sin exigir reiniciar la aplicación ni recargar todo).
    if (m_generationWidget)
        m_generationWidget->sincronizarDocentes();
    m_contenedorVistas->setCurrentIndex(4);
    activarBoton(m_btnGeneracion);
}

void MainWindow::mostrarVisualizacion() {
    m_contenedorVistas->setCurrentIndex(6);
    activarBoton(m_btnVisualizacion);
}

void MainWindow::aplicarTemaGlobal(bool modoOscuro) {
    qApp->setProperty("isDarkMode", modoOscuro);

    if (modoOscuro) {
        // === TEMA OSCURO GLOBAL ===
        qApp->setStyleSheet(
            // 1. CORRECCIÓN: Solo aplicar fondo base a las ventanas contenedoras, no a todo QWidget
            "QMainWindow, QDialog { background-color: #121212; color: #ffffff; }"

            // Paneles, tarjetas, tablas y áreas
            "QFrame, QMenu, QTableWidget, QTableView, QScrollArea, QStackedWidget { background-color: #1e1e1e; color: #ffffff; border: 1px solid #333333; border-radius: 8px; }"

            // Cajas de texto y selects en los formularios
            "QLineEdit, QComboBox, QTextEdit, QSpinBox { background-color: #2a2a2a; color: #ffffff; border: 1px solid #444444; border-radius: 6px; padding: 6px; }"
            "QSpinBox { padding-right: 24px; }"
            "QSpinBox::up-button, QSpinBox::down-button { subcontrol-origin: padding; border: none; background: #2a2a2a; width: 16px; margin-right: 2px; }"
            "QSpinBox::up-button { subcontrol-position: top right; margin-top: 2px; }"
            "QSpinBox::down-button { subcontrol-position: bottom right; margin-bottom: 2px; }"
            "QSpinBox::up-arrow { width: 0; height: 0; border-left: 3px solid transparent; border-right: 3px solid transparent; border-bottom: 4px solid #ffffff; }"
            "QSpinBox::down-arrow { width: 0; height: 0; border-left: 3px solid transparent; border-right: 3px solid transparent; border-top: 4px solid #ffffff; }"
            "QLineEdit:focus, QComboBox:focus { border: 1px solid #3b82f6; }"
            // Lista emergente de los desplegables (es una ventana aparte y, sin
            // esto, puede conservar la paleta oscura del sistema con texto oscuro)
            "QComboBox QAbstractItemView { background-color: #2a2a2a; color: #ffffff; border: 1px solid #444444; selection-background-color: #3b82f6; selection-color: #ffffff; outline: none; }"
            "QComboBox QAbstractItemView::item { background-color: #2a2a2a; color: #ffffff; padding: 4px 8px; }"
            "QComboBox QAbstractItemView::item:selected { background-color: #3b82f6; color: #ffffff; }"

            // Excepciones estructurales
            "#FondoPrincipal { background-color: #121212; border: none; }"
            "#Sidebar { background-color: #121212; border-right: 1px solid #333333; border-radius: 0px; }"
            "#TopHeader { background-color: #121212; border-bottom: 1px solid #333333; border-radius: 0px; }"
            "#RightContainer, #ContenedorVistas { background: transparent; border: none; }"

            // Textos
            "QLabel { background: transparent; color: #ffffff; border: none; }"
            "QCheckBox { color: #ffffff; background: transparent; }"
            "QHeaderView::section { background-color: #252525; color: #ffffff; border: none; border-bottom: 1px solid #333333; padding: 12px; }"

            // Menú desplegable
            "#MenuIcono { background: transparent; color: #ffffff; border: none; }"
            "QMenu::item { background-color: transparent; padding: 8px 40px 8px 20px; color: #ffffff; }"
            "QMenu::item:selected { background-color: #333333; }"
            "QMenu::separator { background: #333333; height: 1px; margin: 4px 0px; }"

            // Pestañas
            "QTabWidget::pane { background-color: #1e1e1e; border: 1px solid #333333; border-radius: 4px; }"
            "QTabBar::tab { background: #121212; color: #aaaaaa; border: 1px solid #333333; padding: 8px 16px; }"
            "QTabBar::tab:selected { background: #1e1e1e; color: #ffffff; font-weight: bold; border-bottom: 2px solid #ffffff; }"
            );
    } else {
        // === TEMA CLARO ORIGINAL ===
        qApp->setStyleSheet(
            // CORRECCIÓN PARA EL TEMA CLARO
            "QMainWindow, QDialog { background-color: #f4f5f7; color: #334155; }"

            "QFrame, QMenu, QTableWidget, QTableView, QScrollArea, QStackedWidget { background-color: white; color: #334155; border: 1px solid #e0e0e0; border-radius: 8px; }"
            "QLineEdit, QComboBox, QTextEdit, QSpinBox { background-color: white; color: #334155; border: 1px solid #cbd5e1; border-radius: 6px; padding: 6px; }"
            "QSpinBox { padding-right: 24px; }"
            "QSpinBox::up-button, QSpinBox::down-button { subcontrol-origin: padding; border: none; background: white; width: 16px; margin-right: 2px; }"
            "QSpinBox::up-button { subcontrol-position: top right; margin-top: 2px; }"
            "QSpinBox::down-button { subcontrol-position: bottom right; margin-bottom: 2px; }"
            "QSpinBox::up-arrow { width: 0; height: 0; border-left: 3px solid transparent; border-right: 3px solid transparent; border-bottom: 4px solid #334155; }"
            "QSpinBox::down-arrow { width: 0; height: 0; border-left: 3px solid transparent; border-right: 3px solid transparent; border-top: 4px solid #334155; }"
            // Lista emergente de los desplegables: fondo blanco y texto oscuro
            // en modo claro, para que la selección siempre sea legible.
            "QComboBox QAbstractItemView { background-color: white; color: #334155; border: 1px solid #cbd5e1; selection-background-color: #dbeafe; selection-color: #0f172a; outline: none; }"
            "QComboBox QAbstractItemView::item { background-color: white; color: #334155; padding: 4px 8px; }"
            "QComboBox QAbstractItemView::item:selected { background-color: #dbeafe; color: #0f172a; }"

            "#FondoPrincipal { background-color: #f4f5f7; border: none; }"
            "#Sidebar { background-color: white; border: none; border-right: 1px solid #e0e0e0; border-radius: 0px; }"
            "#TopHeader { background-color: white; border: none; border-bottom: 1px solid #e0e0e0; border-radius: 0px; }"
            "#RightContainer, #ContenedorVistas { background: transparent; border: none; }"

            "QLabel { background: transparent; color: #334155; border: none; }"
            "QCheckBox { color: #334155; background: transparent; }"
            "QHeaderView::section { background-color: white; color: #374151; border: none; border-bottom: 1px solid #e0e0e0; padding: 12px; }"

            "#MenuIcono { background: transparent; color: #334155; border: none; }"
            "QMenu::item { background-color: transparent; padding: 8px 40px 8px 20px; color: #1e293b; }"
            "QMenu::item:selected { background-color: #f1f5f9; }"
            "QMenu::separator { background: #e2e8f0; height: 1px; margin: 4px 0px; }"

            "QTabWidget::pane { background-color: white; border-top: 1px solid #e2e8f0; border-radius: 0px; }"
            "QTabBar::tab { background: #f8fafc; color: #64748b; border: 1px solid #e2e8f0; padding: 8px 16px; }"
            "QTabBar::tab:selected { background: white; color: #0f172a; font-weight: bold; border-bottom: 2px solid #243c8a; }"
            );
    }

    // Refrescar vistas
    int index = m_contenedorVistas->currentIndex();
    if (index == 0) mostrarInicio();
    else if (index == 1) mostrarDocentes();
    else if (index == 2) mostrarAulas();
    else if (index == 3) mostrarAsignaturas();
    else if (index == 4) mostrarGeneracion();
    else if (index == 6) mostrarVisualizacion();

    if (auto dashboard = qobject_cast<DashboardWidget*>(m_contenedorVistas->widget(0))) {
        dashboard->actualizarTema(modoOscuro);
    }
    if (auto teachers = qobject_cast<TeacherListWidget*>(m_contenedorVistas->widget(1))) {
        teachers->actualizarTema(modoOscuro);
    }
    if (auto classrooms = qobject_cast<ClassroomListWidget*>(m_contenedorVistas->widget(2))) {
        classrooms->actualizarTema(modoOscuro);
    }
    if (auto subjects = qobject_cast<SubjectListWidget*>(m_contenedorVistas->widget(3))) {
        subjects->actualizarTema(modoOscuro);
    }
    if (auto generacion = qobject_cast<ScheduleGenerationWidget*>(m_contenedorVistas->widget(4))) {
        generacion->actualizarTema(modoOscuro);
    }
}

void MainWindow::abrirConfiguracion() {
    SettingsDialog dialog(this);
    dialog.setNucleoDatos(m_nucleo);

    connect(&dialog, &SettingsDialog::themeChanged, this, &MainWindow::aplicarTemaGlobal);

    if (dialog.exec() == QDialog::Accepted) {
        // Días / aula fija se guardan en QSettings: la vista de generación los
        // relee para no quedar con los valores anteriores.
        if (auto generacion =
                qobject_cast<ScheduleGenerationWidget*>(m_contenedorVistas->widget(4)))
            generacion->recargarConfiguracionAvanzada();

        // La rejilla docente depende de los días, los turnos y la duración.
        if (auto docentes =
                qobject_cast<TeacherListWidget*>(m_contenedorVistas->widget(1)))
            docentes->recargarConfiguracion();
    }
}