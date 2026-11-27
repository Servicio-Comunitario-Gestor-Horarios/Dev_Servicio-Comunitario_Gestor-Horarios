#pragma once

/**
 * @file exportador_horarios_excel.hpp
 * @brief Exportación de los horarios de visualización a dos libros de Excel.
 *
 * Se generan dos archivos independientes, `Horarios_Profesores.xlsx` y
 * `Horarios_Estudiantes.xlsx`. Cada horario se escribe en su propia hoja con
 * el formato de los ejemplos entregados por el centro: cabecera, rejilla y
 * distribución de horas completas. Así, al exportar a PDF, cada hoja cabe en
 * una página y ninguna tabla queda partida.
 *
 * No se usa ninguna librería externa: el libro se escribe como OOXML dentro de
 * un ZIP sin compresión (método "stored"), con CRC32 propio.
 */

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace ExportadorHorariosExcel {

struct Resultado
{
    bool ok = false;
    QString error;
    QString rutaProfesores;
    QString rutaEstudiantes;
};

/** Construye el libro de profesores en memoria (útil también para pruebas). */
QByteArray construirLibroProfesores(const QJsonObject& datos,
                                    QString* error = nullptr);

/** Construye el libro de estudiantes en memoria (útil también para pruebas). */
QByteArray construirLibroEstudiantes(const QJsonObject& datos,
                                     QString* error = nullptr);

/** Escribe ambos libros en `directorio`. */
Resultado exportarTodo(const QJsonObject& datos, const QString& directorio);

/** Escribe un libro ya construido. */
bool escribirArchivo(const QString& ruta, const QByteArray& contenido,
                     QString* error = nullptr);

} // namespace ExportadorHorariosExcel
