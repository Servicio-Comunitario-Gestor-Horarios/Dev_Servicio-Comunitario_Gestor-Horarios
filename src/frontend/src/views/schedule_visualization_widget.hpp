#pragma once

#include <QWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>
#include <QMap>
#include <QString>
#include <middleware/internalclient.h>
#include <middleware/messages.h>

class TeacherScheduleDialog;
class StudentScheduleDialog;
class NucleoDatos;

class ScheduleVisualizationWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ScheduleVisualizationWidget(QWidget *parent = nullptr);
    void setClient(InternalClient* client);
    /// Núcleo de datos para validar disponibilidad y tipo de aula al editar.
    void setNucleoDatos(NucleoDatos* nucleo);

    /// Directorio donde viven los horarios (AppData/.../schedules).
    QString schedulesDirectory() const { return m_schedulesDir; }

    /// Archivo del horario cargado; vacío si vino del backend sin archivo.
    void setCurrentSchedulePath(const QString& ruta) { m_currentSchedulePath = ruta; }
    QString currentSchedulePath() const { return m_currentSchedulePath; }

    /// Carga en memoria un horario en formato de visualización ("teachers"
    /// y/o "years") y habilita los botones de vista. No abre diálogos.
    void loadSchedules(const QJsonObject& datos);

private slots:
    void onTeacherSchedulesClicked();
    void onStudentSchedulesClicked();
    void onLoadScheduleClicked();
    void onExportarExcelClicked();
    void onRespuestaRecibida(const QJsonObject& respuesta);

private:
    void setupUi();
    void ensureSchedulesDirectory();
    void sendRequest(const QString& op, const QJsonObject& payload);
    void showTeacherSchedules(const QJsonObject& data);
    void showStudentSchedules(const QJsonObject& data);
    void handleTeacherSchedulesResponse(const QJsonObject& respuesta);
    void handleStudentSchedulesResponse(const QJsonObject& respuesta);

    QPushButton* m_btnTeacherSchedules = nullptr;
    QPushButton* m_btnStudentSchedules = nullptr;
    QPushButton* m_btnLoadSchedule = nullptr;
    QPushButton* m_btnExportExcel = nullptr;
    InternalClient* m_client = nullptr;
    NucleoDatos* m_nucleo = nullptr;
    QJsonObject m_pendingRequest;
    QString m_schedulesDir;
    QString m_currentSchedulePath;

    // Datos cargados
    QJsonObject m_loadedTeacherSchedules;
    QJsonObject m_loadedStudentSchedules;
    bool m_hasLoadedData = false;
};