#pragma once

/**
 * @file horario_archivo.hpp
 * @brief Lectura y guardado atómico del documento JSON de horarios.
 *
 * Antes de sobrescribir un horario existente se crea un respaldo con marca de
 * tiempo. La escritura usa `QSaveFile` para no dejar el archivo a medias si
 * falla el disco.
 */

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

namespace HorarioArchivo {

struct ResultadoGuardado {
    bool ok = false;
    QString ruta;
    QString respaldo;
    QString error;
};

inline QString rutaDeRespaldo(const QString& ruta)
{
    const QFileInfo info(ruta);
    const QString sello =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString base = info.completeBaseName();
    const QString extension = info.suffix();

    QString nombre = QStringLiteral("%1_respaldo_%2").arg(base, sello);
    if (!extension.isEmpty())
        nombre += QLatin1Char('.') + extension;

    QString candidato = info.dir().filePath(nombre);
    int sufijo = 2;
    while (QFile::exists(candidato)) {
        QString alterno = QStringLiteral("%1_respaldo_%2_%3").arg(base, sello)
                              .arg(sufijo++);
        if (!extension.isEmpty())
            alterno += QLatin1Char('.') + extension;
        candidato = info.dir().filePath(alterno);
    }
    return candidato;
}

inline ResultadoGuardado guardar(const QString& ruta, const QJsonObject& datos,
                                 bool crearRespaldo)
{
    ResultadoGuardado resultado;
    resultado.ruta = ruta;

    if (ruta.trimmed().isEmpty()) {
        resultado.error = QStringLiteral("No se indicó la ruta del horario.");
        return resultado;
    }

    const QFileInfo info(ruta);
    if (!QDir().mkpath(info.absolutePath())) {
        resultado.error = QStringLiteral("No se pudo crear la carpeta del horario.");
        return resultado;
    }

    if (crearRespaldo && info.exists()) {
        resultado.respaldo = rutaDeRespaldo(ruta);
        if (!QFile::copy(ruta, resultado.respaldo)) {
            resultado.error = QStringLiteral("No se pudo crear el respaldo del horario.");
            resultado.respaldo.clear();
            return resultado;
        }
    }

    QSaveFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly)) {
        resultado.error = QStringLiteral("No se pudo abrir el horario para guardar: %1")
                              .arg(archivo.errorString());
        return resultado;
    }

    archivo.write(QJsonDocument(datos).toJson(QJsonDocument::Indented));
    if (!archivo.commit()) {
        resultado.error = QStringLiteral("No se pudo guardar el horario: %1")
                              .arg(archivo.errorString());
        return resultado;
    }

    resultado.ok = true;
    return resultado;
}

inline QJsonObject leer(const QString& ruta, QString* error)
{
    if (error)
        error->clear();

    QFile archivo(ruta);
    if (!archivo.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("No se pudo abrir el horario: %1")
                         .arg(archivo.errorString());
        return {};
    }

    QJsonParseError parse;
    const QJsonDocument documento =
        QJsonDocument::fromJson(archivo.readAll(), &parse);
    if (documento.isNull() || !documento.isObject()) {
        if (error)
            *error = QStringLiteral("El archivo no contiene un horario JSON válido: %1")
                         .arg(parse.errorString());
        return {};
    }
    return documento.object();
}

} // namespace HorarioArchivo
