/**
 * @file exportador_horarios_excel.cpp
 * @brief Escritura mínima de XLSX para los horarios de la visualización.
 */

#include "exportador_horarios_excel.hpp"

#include "dialogs/schedule_model.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace ExportadorHorariosExcel {
namespace {

constexpr int kColumnas = 7;

// Anchos en unidades de Excel. La rejilla y la distribución comparten columnas.
constexpr int kAnchoNumero = 10;
constexpr int kAnchoHoras = 22;
constexpr int kAnchoDia = 20;
constexpr int kAnchoTotal = 14;

// Anchos útiles de las celdas combinadas de "DISTRIBUCION DE HORAS".
constexpr int kAnchoArea = kAnchoNumero + kAnchoHoras - 2;
constexpr int kAnchoDetalle = kAnchoDia * 3 - 2;
constexpr int kAnchoTotalCombinado = kAnchoTotal * 2 - 2;

// Índices de `cellXfs` en styles.xml (ver `stylesXml()`).
enum Estilo {
    kTitulo = 1,
    kSubtitulo = 2,
    kCuerpo = 3,
    kCuerpoCentrado = 4,
    kCabecera = 5,
    kCeldaBold = 6,
    kCeldaNormal = 7,
    kCeldaBoldCebra = 8,
    kCeldaNormalCebra = 9,
    kEvento = 11,
    kTotal = 15,
};

QString escaparXml(const QString& texto)
{
    QString salida;
    salida.reserve(texto.size());
    for (const QChar& c : texto) {
        switch (c.unicode()) {
        case '&': salida += QStringLiteral("&amp;"); break;
        case '<': salida += QStringLiteral("&lt;"); break;
        case '>': salida += QStringLiteral("&gt;"); break;
        case '"': salida += QStringLiteral("&quot;"); break;
        case '\'': salida += QStringLiteral("&apos;"); break;
        case '\n': salida += QStringLiteral("&#10;"); break;
        case '\r': salida += QStringLiteral("&#13;"); break;
        default:
            if (c.unicode() < 0x20) {
                salida += QString("&#%1;").arg(c.unicode());
            } else {
                salida += c;
            }
        }
    }
    return salida;
}

QString nombreColumna(int columna)
{
    QString nombre;
    int n = columna;
    while (n > 0) {
        const int resto = (n - 1) % 26;
        nombre.prepend(QChar(QLatin1Char('A').unicode() + resto));
        n = (n - 1) / 26;
    }
    return nombre;
}

QString referencia(int fila, int columna)
{
    return nombreColumna(columna) + QString::number(fila);
}

struct Celda {
    int fila = 0;
    int columna = 0;
    int estilo = 0;
    QString texto;
    bool esNumero = false;
    double numero = 0.0;
    bool esFormula = false;
    QString formula;
};

/** Acumula celdas, alturas y combinaciones de una hoja. */
class ConstructorHoja
{
public:
    void ponerTexto(int fila, int columna, const QString& texto, int estilo)
    {
        Celda c;
        c.fila = fila;
        c.columna = columna;
        c.estilo = estilo;
        c.texto = texto;
        guardar(c);
    }

    void ponerNumero(int fila, int columna, double numero, int estilo)
    {
        Celda c;
        c.fila = fila;
        c.columna = columna;
        c.estilo = estilo;
        c.esNumero = true;
        c.numero = numero;
        guardar(c);
    }

    void ponerFormula(int fila, int columna, const QString& formula,
                      double cache, int estilo)
    {
        Celda c;
        c.fila = fila;
        c.columna = columna;
        c.estilo = estilo;
        c.esFormula = true;
        c.formula = formula;
        c.esNumero = true;
        c.numero = cache;
        guardar(c);
    }

    void ponerVacia(int fila, int columna, int estilo)
    {
        Celda c;
        c.fila = fila;
        c.columna = columna;
        c.estilo = estilo;
        guardar(c);
    }

    void anadirFila(int fila, int altura = 0)
    {
        m_filas.insert(fila);
        m_maxFila = qMax(m_maxFila, fila);
        if (altura > 0)
            m_alturas.insert(fila, altura);
    }

    void combinar(int fila1, int col1, int fila2, int col2)
    {
        if (fila1 == fila2 && col1 == col2) return;
        const QString ref = QString("%1:%2").arg(referencia(fila1, col1),
                                                 referencia(fila2, col2));
        if (!m_combinaciones.contains(ref))
            m_combinaciones.append(ref);
    }

    /** Combinación de tabla: todas las celdas cubiertas reciben el mismo
     *  estilo para que el borde no se pierda en los lados de la unión. */
    void combinarConEstilo(int fila1, int col1, int fila2, int col2, int estilo)
    {
        combinar(fila1, col1, fila2, col2);
        for (int fila = fila1; fila <= fila2; ++fila) {
            for (int columna = col1; columna <= col2; ++columna) {
                if (fila == fila1 && columna == col1) continue;
                ponerVacia(fila, columna, estilo);
            }
        }
    }

    int ultimaFila() const
    {
        return m_maxFila;
    }

    QByteArray xml() const
    {
        QList<int> filas = QList<int>(m_filas.cbegin(), m_filas.cend());
        for (auto it = m_celdas.constBegin(); it != m_celdas.constEnd(); ++it)
            if (!m_filas.contains(it.key()))
                filas.append(it.key());
        std::sort(filas.begin(), filas.end());
        filas.erase(std::unique(filas.begin(), filas.end()), filas.end());

        QString salida = QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
            "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            "<sheetPr><pageSetUpPr fitToPage=\"1\"/></sheetPr>"
            "<dimension ref=\"A1:%1%2\"/>"
            "<sheetViews><sheetView workbookViewId=\"0\"/></sheetViews>"
            "<sheetFormatPr defaultRowHeight=\"15\"/>"
            "<cols>"
            "<col min=\"1\" max=\"1\" width=\"%3\" customWidth=\"1\"/>"
            "<col min=\"2\" max=\"2\" width=\"%4\" customWidth=\"1\"/>"
            "<col min=\"3\" max=\"5\" width=\"%5\" customWidth=\"1\"/>"
            "<col min=\"6\" max=\"7\" width=\"%6\" customWidth=\"1\"/>"
            "</cols>"
            "<sheetData>")
                             .arg(nombreColumna(kColumnas))
                             .arg(qMax(1, m_maxFila))
                             .arg(kAnchoNumero)
                             .arg(kAnchoHoras)
                             .arg(kAnchoDia)
                             .arg(kAnchoTotal);

        for (const int fila : filas) {
            const auto altura = m_alturas.constFind(fila);
            if (altura == m_alturas.constEnd() || altura.value() <= 0) {
                salida += QStringLiteral("<row r=\"%1\">").arg(fila);
            } else {
                salida += QStringLiteral("<row r=\"%1\" ht=\"%2\" customHeight=\"1\">")
                              .arg(fila).arg(altura.value());
            }

            const auto columnas = m_celdas.constFind(fila);
            if (columnas != m_celdas.constEnd()) {
                for (auto celda = columnas.value().constBegin();
                     celda != columnas.value().constEnd(); ++celda) {
                    salida += celdaXml(celda.value());
                }
            }
            salida += QStringLiteral("</row>");
        }

        salida += QStringLiteral("</sheetData>");
        if (!m_combinaciones.isEmpty()) {
            salida += QStringLiteral("<mergeCells count=\"%1\">").arg(m_combinaciones.size());
            for (const QString& ref : m_combinaciones)
                salida += QStringLiteral("<mergeCell ref=\"%1\"/>").arg(ref);
            salida += QStringLiteral("</mergeCells>");
        }
        salida += QStringLiteral(
            "<printOptions horizontalCentered=\"1\"/>"
            "<pageMargins left=\"0.5\" right=\"0.5\" top=\"0.5\" bottom=\"0.5\""
            " header=\"0.2\" footer=\"0.2\"/>"
            "<pageSetup paperSize=\"9\" orientation=\"landscape\""
            " fitToWidth=\"1\" fitToHeight=\"1\"/>"
            "</worksheet>");
        return salida.toUtf8();
    }

private:
    void guardar(const Celda& c)
    {
        m_celdas[c.fila][c.columna] = c;
        anadirFila(c.fila);
        m_maxFila = qMax(m_maxFila, c.fila);
    }

    static QString celdaXml(const Celda& c)
    {
        const QString ref = referencia(c.fila, c.columna);
        const QString apertura = QStringLiteral("<c r=\"%1\" s=\"%2\"")
                                     .arg(ref).arg(c.estilo);
        if (c.esFormula) {
            return QStringLiteral("%1><f>%2</f><v>%3</v></c>")
                .arg(apertura, escaparXml(c.formula),
                     QString::number(c.numero, 'f', 0));
        }
        if (c.esNumero) {
            return QStringLiteral("%1><v>%2</v></c>")
                .arg(apertura, QString::number(c.numero, 'f', 0));
        }
        if (c.texto.isEmpty())
            return apertura + QStringLiteral("/>");
        return QStringLiteral("%1 t=\"inlineStr\"><is><t xml:space=\"preserve\">%2</t></is></c>")
            .arg(apertura, escaparXml(c.texto));
    }

    QMap<int, QMap<int, Celda>> m_celdas;
    QSet<int> m_filas;
    QMap<int, int> m_alturas;
    QStringList m_combinaciones;
    int m_maxFila = 1;
};

QString stylesXml()
{
    return QStringLiteral(R"xml(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">
<fonts count="6">
 <font><name val="Calibri"/><family val="2"/><color rgb="FF1B2631"/><sz val="11"/></font>
 <font><name val="Calibri"/><b val="1"/><color rgb="FF1B2631"/><sz val="12"/></font>
 <font><name val="Calibri"/><b val="1"/><color rgb="FF2C3E50"/><sz val="11"/></font>
 <font><name val="Calibri"/><b val="1"/><color rgb="FF1B2631"/><sz val="10"/></font>
 <font><name val="Calibri"/><b val="1"/><color rgb="FFFFFFFF"/><sz val="10"/></font>
 <font><name val="Calibri"/><color rgb="FF1B2631"/><sz val="10"/></font>
</fonts>
<fills count="6">
 <fill><patternFill patternType="none"/></fill>
 <fill><patternFill patternType="gray125"/></fill>
 <fill><patternFill patternType="solid"><fgColor rgb="FF2C3E50"/><bgColor rgb="FF2C3E50"/></patternFill></fill>
 <fill><patternFill patternType="solid"><fgColor rgb="FFF4F6F7"/><bgColor rgb="FFF4F6F7"/></patternFill></fill>
 <fill><patternFill patternType="solid"><fgColor rgb="FFEAEDED"/><bgColor rgb="FFEAEDED"/></patternFill></fill>
 <fill><patternFill patternType="solid"><fgColor rgb="FFEBF5FB"/><bgColor rgb="FFEBF5FB"/></patternFill></fill>
</fills>
<borders count="2">
 <border><left/><right/><top/><bottom/><diagonal/></border>
 <border><left style="thin"><color rgb="FFBDC3C7"/></left><right style="thin"><color rgb="FFBDC3C7"/></right><top style="thin"><color rgb="FFBDC3C7"/></top><bottom style="thin"><color rgb="FFBDC3C7"/></bottom><diagonal/></border>
</borders>
<cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs>
<cellXfs count="16">
 <xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
 <xf numFmtId="0" fontId="1" fillId="0" borderId="0" xfId="0" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="2" fillId="0" borderId="0" xfId="0" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="3" fillId="0" borderId="0" xfId="0" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="3" fillId="0" borderId="0" xfId="0" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="4" fillId="2" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="3" fillId="0" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="5" fillId="0" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="3" fillId="3" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="5" fillId="3" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
 <xf numFmtId="0" fontId="3" fillId="4" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
 <xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
 <xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
 <xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/>
 <xf numFmtId="0" fontId="5" fillId="5" borderId="1" xfId="0" applyBorder="1" applyAlignment="1"><alignment horizontal="center" vertical="center" wrapText="1"/></xf>
</cellXfs>
<cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles>
<dxfs count="0"/>
</styleSheet>)xml");
}

QString referenciaImpresion(const QString& sheetName, int ultimaFila)
{
    QString hoja = sheetName;
    hoja.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("'%1'!$A$1:$%2%3")
        .arg(hoja, nombreColumna(kColumnas), QString::number(qMax(1, ultimaFila)));
}

QString workbookXml(const QStringList& nombres, const QVector<int>& ultimasFilas)
{
    QString hojas;
    QString areas;
    for (int i = 0; i < nombres.size(); ++i) {
        hojas += QStringLiteral("<sheet name=\"%1\" sheetId=\"%2\" r:id=\"rId%2\"/>")
                     .arg(escaparXml(nombres.at(i)), QString::number(i + 1));
        areas += QStringLiteral(
                     "<definedName name=\"_xlnm.Print_Area\" localSheetId=\"%1\">%2</definedName>")
                     .arg(QString::number(i),
                          escaparXml(referenciaImpresion(nombres.at(i), ultimasFilas.at(i))));
    }

    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\""
        " xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<bookViews><workbookView xWindow=\"0\" yWindow=\"0\" windowWidth=\"20000\" windowHeight=\"12000\"/></bookViews>"
        "<sheets>%1</sheets>"
        "<definedNames>%2</definedNames>"
        "<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/>"
        "</workbook>").arg(hojas, areas);
}

QString contentTypesXml(int numeroHojas)
{
    QString salida = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>");
    for (int i = 1; i <= numeroHojas; ++i) {
        salida += QStringLiteral(
                      "<Override PartName=\"/xl/worksheets/sheet%1.xml\""
                      " ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>")
                      .arg(i);
    }
    salida += QStringLiteral(
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>"
        "</Types>");
    return salida;
}

QString propiedadesCore()
{
    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\""
        " xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
        " xmlns:dcterms=\"http://purl.org/dc/terms/\""
        " xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"
        "<dc:title>Horarios del centro</dc:title>"
        "<dc:creator>Gestor de Horarios</dc:creator>"
        "</cp:coreProperties>");
}

QString propiedadesApp()
{
    return QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\">"
        "<Application>Gestor de Horarios</Application>"
        "</Properties>");
}

struct EntradaZip {
    QByteArray nombre;
    QByteArray datos;
    quint32 crc = 0;
    quint32 offset = 0;
};

quint32 crc32(const QByteArray& datos)
{
    static quint32 tabla[256] = {};
    static bool inicializada = false;
    if (!inicializada) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 v = i;
            for (int k = 0; k < 8; ++k)
                v = (v & 1u) ? (0xEDB88320u ^ (v >> 1)) : (v >> 1);
            tabla[i] = v;
        }
        inicializada = true;
    }

    quint32 crc = 0xFFFFFFFFu;
    for (const char c : datos) {
        const auto byte = static_cast<quint8>(c);
        crc = tabla[(crc ^ byte) & 0xFFu] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

void anadirU16(QByteArray& salida, quint16 valor)
{
    salida.append(static_cast<char>(valor & 0xFFu));
    salida.append(static_cast<char>((valor >> 8) & 0xFFu));
}

void anadirU32(QByteArray& salida, quint32 valor)
{
    for (int i = 0; i < 4; ++i)
        salida.append(static_cast<char>((valor >> (8 * i)) & 0xFFu));
}

QByteArray comprimirSinCompresion(const QList<EntradaZip>& entradas)
{
    QByteArray salida;
    QList<EntradaZip> copia = entradas;
    for (EntradaZip& e : copia) {
        e.crc = crc32(e.datos);
        e.offset = static_cast<quint32>(salida.size());

        anadirU32(salida, 0x04034b50u); // local file header
        anadirU16(salida, 20);          // versión necesaria
        anadirU16(salida, 0x0800u);     // nombres UTF-8
        anadirU16(salida, 0);           // stored
        anadirU16(salida, 0);           // hora
        anadirU16(salida, 0x0021u);     // fecha (1980-01-01)
        anadirU32(salida, e.crc);
        anadirU32(salida, static_cast<quint32>(e.datos.size()));
        anadirU32(salida, static_cast<quint32>(e.datos.size()));
        anadirU16(salida, static_cast<quint16>(e.nombre.size()));
        anadirU16(salida, 0);
        salida.append(e.nombre);
        salida.append(e.datos);
    }

    const quint32 inicioCentral = static_cast<quint32>(salida.size());
    for (const EntradaZip& e : copia) {
        anadirU32(salida, 0x02014b50u); // central directory header
        anadirU16(salida, 20);          // versión de creación
        anadirU16(salida, 20);          // versión necesaria
        anadirU16(salida, 0x0800u);
        anadirU16(salida, 0);
        anadirU16(salida, 0);
        anadirU16(salida, 0x0021u);
        anadirU32(salida, e.crc);
        anadirU32(salida, static_cast<quint32>(e.datos.size()));
        anadirU32(salida, static_cast<quint32>(e.datos.size()));
        anadirU16(salida, static_cast<quint16>(e.nombre.size()));
        anadirU16(salida, 0); // extra
        anadirU16(salida, 0); // comentario
        anadirU16(salida, 0); // disco
        anadirU16(salida, 0); // atributos internos
        anadirU32(salida, 0); // atributos externos
        anadirU32(salida, e.offset);
        salida.append(e.nombre);
    }

    const quint32 tamanoCentral = static_cast<quint32>(salida.size()) - inicioCentral;
    anadirU32(salida, 0x06054b50u); // end of central directory
    anadirU16(salida, 0);
    anadirU16(salida, 0);
    anadirU16(salida, static_cast<quint16>(copia.size()));
    anadirU16(salida, static_cast<quint16>(copia.size()));
    anadirU32(salida, tamanoCentral);
    anadirU32(salida, inicioCentral);
    anadirU16(salida, 0);
    return salida;
}

/// Sanea el nombre de una hoja para Excel: quita caracteres no permitidos, recorta a 31
/// y evita nombres vacíos. La unicidad se resuelve en `nombreHojaUnico`.
QString sanearNombreHoja(QString base)
{
    base = base.simplified();
    static const QRegularExpression invalidos(QStringLiteral(R"([:\\/?*\[\]])"));
    base.replace(invalidos, QStringLiteral("-"));
    while (base.startsWith(QLatin1Char('\'')))
        base.remove(0, 1);
    while (base.endsWith(QLatin1Char('\'')))
        base.chop(1);
    base = base.trimmed();
    return base.left(31);
}

QString nombreHojaUnico(const QString& base, QSet<QString>& usados)
{
    QString limpio = sanearNombreHoja(base);
    if (limpio.isEmpty())
        limpio = QStringLiteral("Hoja");

    QString candidato = limpio;
    int numero = 2;
    while (usados.contains(candidato.toCaseFolded())) {
        const QString sufijo = QStringLiteral(" (%1)").arg(numero++);
        candidato = limpio.left(qMax(1, 31 - sufijo.size())) + sufijo;
    }
    usados.insert(candidato.toCaseFolded());
    return candidato;
}

QByteArray construirLibro(const QJsonObject& datos, const QString& nombreBase,
                          const QVector<ConstructorHoja>& hojas,
                          const QStringList& nombresHojas = {})
{
    QVector<ConstructorHoja> libros = hojas;
    if (libros.isEmpty())
        libros.append(ConstructorHoja());

    QStringList nombres;
    QVector<int> ultimasFilas;
    QSet<QString> usados;
    for (int i = 0; i < libros.size(); ++i) {
        QString base = nombresHojas.value(i).trimmed();
        if (base.isEmpty())
            base = QStringLiteral("%1 %2").arg(nombreBase).arg(i + 1);
        nombres.append(nombreHojaUnico(base, usados));
        ultimasFilas.append(libros.at(i).ultimaFila());
    }

    QList<EntradaZip> entradas;
    const auto anadir = [&entradas](const QByteArray& nombre, const QByteArray& contenido) {
        EntradaZip e;
        e.nombre = nombre;
        e.datos = contenido;
        entradas.append(e);
    };

    anadir("[Content_Types].xml", contentTypesXml(libros.size()).toUtf8());
    anadir("_rels/.rels",
           QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                          "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                          "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
                          "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
                          "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties\" Target=\"docProps/app.xml\"/>"
                          "</Relationships>").toUtf8());
    anadir("docProps/core.xml", propiedadesCore().toUtf8());
    anadir("docProps/app.xml", propiedadesApp().toUtf8());
    anadir("xl/workbook.xml", workbookXml(nombres, ultimasFilas).toUtf8());
    QString rels = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    for (int i = 0; i < libros.size(); ++i) {
        rels += QStringLiteral(
                    "<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%1.xml\"/>")
                    .arg(i + 1);
    }
    rels += QStringLiteral(
                "<Relationship Id=\"rId%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
                "</Relationships>")
                .arg(libros.size() + 1);
    anadir("xl/_rels/workbook.xml.rels", rels.toUtf8());

    anadir("xl/styles.xml", stylesXml().toUtf8());
    for (int i = 0; i < libros.size(); ++i) {
        anadir(QStringLiteral("xl/worksheets/sheet%1.xml").arg(i + 1).toUtf8(),
               libros.at(i).xml());
    }
    Q_UNUSED(datos);
    return comprimirSinCompresion(entradas);
}

QString textoNoVacio(const QString& texto, const QString& porDefecto = QString())
{
    const QString s = texto.trimmed();
    return s.isEmpty() ? porDefecto : s;
}

QString seccionCorta(const QString& nombre)
{
    const QStringList partes = nombre.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (partes.isEmpty()) return QString();
    if (partes.size() >= 2 && partes.at(partes.size() - 2).contains(QStringLiteral("AÑO"), Qt::CaseInsensitive))
        return partes.last();
    return partes.last();
}

int diaPara(const ScheduleModel::GridSpec& g, int dia)
{
    const int maxDias = qMin(7, qMax(1, g.numDias > 0 ? g.numDias : 5));
    return (dia >= 1 && dia <= maxDias) ? dia : 0;
}

int numDiasEfectivos(const ScheduleModel::GridSpec& g)
{
    return qMin(7, qMax(1, g.numDias > 0 ? g.numDias : 5));
}

QString horasTitulo(const QJsonObject& datos)
{
    //Los ejemplos del centro fijan estos cursos escolares en la cabecera.
    const QJsonObject meta = datos.value(QStringLiteral("_meta")).toObject();
    const QString fecha = meta.value(QStringLiteral("fecha_generacion")).toString();
    if (fecha.size() >= 4) {
        const int anio = fecha.left(4).toInt();
        if (anio > 2000)
            return QStringLiteral("AÑO ESCOLAR %1-%2").arg(anio).arg(anio + 1);
    }
    return QStringLiteral("AÑO ESCOLAR 2025-2026");
}

QString textoBloque(const ScheduleModel::Block& b, bool esDocente)
{
    const QString materia = textoNoVacio(b.materia, QStringLiteral("—"));
    if (!esDocente) return materia;
    const QString curso = textoNoVacio(b.curso);
    return curso.isEmpty() ? materia : materia + QStringLiteral("\n") + curso;
}

/** Número de líneas que ocupa un texto al aplicar wrapText. */
int lineasTexto(const QString& texto, int anchoColumna)
{
    const int util = qMax(8, anchoColumna - 2); // holgura para los márgenes de celda
    int lineas = 0;
    for (const QString& trozo : texto.split(QLatin1Char('\n'))) {
        const QString s = trozo.trimmed();
        lineas += s.isEmpty()
                      ? 1
                      : static_cast<int>(std::ceil(static_cast<double>(s.size()) / util));
    }
    return qMax(1, lineas);
}

/** 12 pt por línea + 6 pt de margen, sin bajar del mínimo del ejemplo. */
int alturaParaLineas(int lineas, int minimo)
{
    return qMax(minimo, lineas * 12 + 6);
}

int alturaFilaRejilla(const QJsonObject& schedule,
                      const QVector<ScheduleModel::RowDef>& filas,
                      int i, int numDias, bool esDocente)
{
    if (filas.at(i).recess) return 24;
    int lineas = lineasTexto(filas.at(i).label, kAnchoHoras);
    for (int dia = 1; dia <= numDias; ++dia) {
        const ScheduleModel::Block b =
            ScheduleModel::getBlock(schedule, dia, filas.at(i).slot);
        if (!b.isEmpty())
            lineas = qMax(lineas, lineasTexto(textoBloque(b, esDocente), kAnchoDia));
    }
    return alturaParaLineas(lineas, 24);
}

/** Repite la cabecera y la rejilla del ejemplo para un horario. */
int escribirBloqueRejilla(ConstructorHoja& hoja, int filaInicio,
                          const QJsonObject& schedule,
                          const ScheduleModel::GridSpec& g,
                          const QVector<ScheduleModel::RowDef>& filas,
                          bool esDocente)
{
    const QStringList dias = ScheduleModel::dayNames();
    const int numDias = numDiasEfectivos(g);

    hoja.ponerTexto(filaInicio, 1, QStringLiteral("N°"), kCabecera);
    hoja.ponerTexto(filaInicio, 2, QStringLiteral("HORAS"), kCabecera);
    for (int dia = 1; dia <= numDias; ++dia)
        hoja.ponerTexto(filaInicio, 2 + dia, dias.at(dia - 1).toUpper(), kCabecera);
    hoja.anadirFila(filaInicio, 20);

    const int primeraFila = filaInicio + 1;
    QVector<QSet<int>> cubiertas(numDias + 1);

    for (int i = 0; i < filas.size(); ++i) {
        const int fila = primeraFila + i;
        const ScheduleModel::RowDef& def = filas.at(i);
        const int estiloGrosor = (i % 2 == 0) ? kCeldaBold : kCeldaBoldCebra;
        const int estiloCelda = (i % 2 == 0) ? kCeldaNormal : kCeldaNormalCebra;

        hoja.ponerNumero(fila, 1, i + 1, estiloGrosor);
        hoja.ponerTexto(fila, 2, def.label, estiloGrosor);
        hoja.anadirFila(fila, alturaFilaRejilla(schedule, filas, i, numDias, esDocente));

        if (def.recess) {
            for (int dia = 1; dia <= numDias; ++dia)
                hoja.ponerTexto(fila, 2 + dia, def.label.toUpper(), kEvento);
            continue;
        }

        for (int dia = 1; dia <= numDias; ++dia) {
            if (cubiertas[dia].contains(i))
                continue;

            const ScheduleModel::Block b = ScheduleModel::getBlock(schedule, dia, def.slot);
            const int columna = 2 + dia;
            if (b.isEmpty()) {
                hoja.ponerVacia(fila, columna, estiloCelda);
                continue;
            }

            int largo = 1;
            if (!b.isEmpty())
                largo = qMax(1, ScheduleModel::largoDeTramo(schedule, filas, i, dia));
            largo = qMin(largo, filas.size() - i);

            hoja.ponerTexto(fila, columna, textoBloque(b, esDocente), estiloCelda);
            if (largo > 1) {
                hoja.combinarConEstilo(fila, columna, fila + largo - 1, columna,
                                       estiloCelda);
                for (int k = 1; k < largo; ++k)
                    cubiertas[dia].insert(i + k);
            }
        }
    }
    return primeraFila + filas.size();
}

struct GrupoHoras {
    QString area;
    QStringList detalle;
    int horas = 0;
};

int alturaFilaDistribucion(const GrupoHoras& grupo)
{
    const int lineas = qMax(lineasTexto(grupo.area, kAnchoArea),
                            lineasTexto(grupo.detalle.join(QStringLiteral(", ")),
                                        kAnchoDetalle));
    return alturaParaLineas(lineas, 20);
}

QVector<GrupoHoras> distribuir(const QJsonObject& schedule,
                               const ScheduleModel::GridSpec& g,
                               const QVector<ScheduleModel::RowDef>& filas,
                               bool esDocente)
{
    QVector<GrupoHoras> grupos;
    QHash<QString, int> indice;
    const int numDias = numDiasEfectivos(g);

    for (const ScheduleModel::RowDef& def : filas) {
        if (def.recess) continue;
        for (int dia = 1; dia <= numDias; ++dia) {
            const ScheduleModel::Block b = ScheduleModel::getBlock(schedule, dia, def.slot);
            if (b.isEmpty()) continue;
            const QString area = textoNoVacio(b.materia);
            if (area.isEmpty()) continue;

            auto it = indice.constFind(area);
            if (it == indice.constEnd()) {
                indice.insert(area, grupos.size());
                GrupoHoras grupo;
                grupo.area = area;
                grupos.append(grupo);
                it = indice.constFind(area);
            }
            GrupoHoras& grupo = grupos[it.value()];
            ++grupo.horas;

            const QString detalle = esDocente ? textoNoVacio(b.curso)
                                              : textoNoVacio(b.profesor);
            if (!detalle.isEmpty() && !grupo.detalle.contains(detalle))
                grupo.detalle.append(detalle);
        }
    }
    return grupos;
}

int escribirDistribucion(ConstructorHoja& hoja, int filaInicio,
                         const QVector<GrupoHoras>& grupos, bool esDocente)
{
    hoja.ponerTexto(filaInicio, 1, QStringLiteral("DISTRIBUCION DE HORAS"), kSubtitulo);
    hoja.combinar(filaInicio, 1, filaInicio, kColumnas);
    hoja.anadirFila(filaInicio, 20);

    const int filaCabecera = filaInicio + 1;
    hoja.ponerTexto(filaCabecera, 1, QStringLiteral("AREA"), kCabecera);
    hoja.combinarConEstilo(filaCabecera, 1, filaCabecera, 2, kCabecera);
    hoja.ponerTexto(filaCabecera, 3,
                    esDocente ? QStringLiteral("SECCION") : QStringLiteral("DOCENTE"),
                    kCabecera);
    hoja.combinarConEstilo(filaCabecera, 3, filaCabecera, 5, kCabecera);
    hoja.ponerTexto(filaCabecera, 6, QStringLiteral("TOTAL"), kCabecera);
    hoja.combinarConEstilo(filaCabecera, 6, filaCabecera, 7, kCabecera);
    hoja.anadirFila(filaCabecera, 20);

    int total = 0;
    int primera = -1;
    int ultima = filaCabecera;
    for (int i = 0; i < grupos.size(); ++i) {
        const int fila = filaCabecera + 1 + i;
        if (primera < 0) primera = fila;
        ultima = fila;
        const int estiloArea = (i % 2 == 0) ? kCeldaBold : kCeldaBoldCebra;
        const int estiloDetalle = (i % 2 == 0) ? kCeldaNormal : kCeldaNormalCebra;

        hoja.ponerTexto(fila, 1, grupos.at(i).area, estiloArea);
        hoja.combinarConEstilo(fila, 1, fila, 2, estiloArea);
        hoja.ponerTexto(fila, 3, grupos.at(i).detalle.join(QStringLiteral(", ")), estiloDetalle);
        hoja.combinarConEstilo(fila, 3, fila, 5, estiloDetalle);
        hoja.ponerNumero(fila, 6, grupos.at(i).horas, estiloDetalle);
        hoja.combinarConEstilo(fila, 6, fila, 7, estiloDetalle);
        hoja.anadirFila(fila, alturaFilaDistribucion(grupos.at(i)));
        total += grupos.at(i).horas;
    }

    int ultimaFila = ultima;
    if (esDocente) {
        const int filaTotal = ultima + 1;
        hoja.ponerTexto(filaTotal, 1, QStringLiteral("TOTAL"), kTotal);
        hoja.combinarConEstilo(filaTotal, 1, filaTotal, 2, kTotal);
        hoja.ponerVacia(filaTotal, 3, kTotal);
        hoja.combinarConEstilo(filaTotal, 3, filaTotal, 5, kTotal);
        if (primera > 0 && ultima >= primera) {
            hoja.ponerFormula(filaTotal, 6,
                              QStringLiteral("SUM(F%1:F%2)").arg(primera).arg(ultima),
                              total, kTotal);
        } else {
            hoja.ponerNumero(filaTotal, 6, 0, kTotal);
        }
        hoja.combinarConEstilo(filaTotal, 6, filaTotal, 7, kTotal);
        hoja.anadirFila(filaTotal, 20);
        ultimaFila = filaTotal;
    }
    return ultimaFila;
}

QString detalleMasFrecuente(const QJsonObject& schedule,
                            const ScheduleModel::GridSpec& g,
                            const QVector<ScheduleModel::RowDef>& filas,
                            bool profesor)
{
    QHash<QString, int> conteo;
    const int numDias = numDiasEfectivos(g);
    for (const ScheduleModel::RowDef& def : filas) {
        if (def.recess) continue;
        for (int dia = 1; dia <= numDias; ++dia) {
            const ScheduleModel::Block b = ScheduleModel::getBlock(schedule, dia, def.slot);
            const QString valor = profesor ? textoNoVacio(b.profesor)
                                           : textoNoVacio(b.curso);
            if (!valor.isEmpty()) ++conteo[valor];
        }
    }

    QString mejor;
    int mejorConteo = 0;
    for (auto it = conteo.constBegin(); it != conteo.constEnd(); ++it) {
        if (it.value() > mejorConteo) {
            mejor = it.key();
            mejorConteo = it.value();
        }
    }
    return mejor;
}

} // namespace

QByteArray construirLibroProfesores(const QJsonObject& datos, QString* error)
{
    if (error) error->clear();
    QVector<ConstructorHoja> hojas;
    QStringList nombresHojas;
    const QJsonArray profesores = datos.value(QStringLiteral("teachers")).toArray();
    const ScheduleModel::GridSpec g = ScheduleModel::parseGrid(datos);

    for (int i = 0; i < profesores.size(); ++i) {
        ConstructorHoja hoja;
        int fila = 1;
        const QJsonObject t = profesores.at(i).toObject();
        const ScheduleModel::Ref ref;
        const QJsonObject schedule = t.value(QStringLiteral("schedule")).toObject();
        const QVector<ScheduleModel::RowDef> filas =
            ScheduleModel::rowsFor(datos, ref);
        const QString nombre = textoNoVacio(t.value(QStringLiteral("name")).toString(),
                                            QStringLiteral("SIN NOMBRE"));
        nombresHojas.append(nombre);

        hoja.ponerTexto(fila, 1, QStringLiteral("NACIONAL ROBERT SERRA – OD-19090701"), kTitulo);
        hoja.combinar(fila, 1, fila, kColumnas);
        hoja.anadirFila(fila, 22);
        hoja.ponerTexto(fila + 1, 1, horasTitulo(datos), kSubtitulo);
        hoja.combinar(fila + 1, 1, fila + 1, kColumnas);
        hoja.anadirFila(fila + 1, 18);
        hoja.ponerTexto(fila + 2, 1,
                        QStringLiteral("HORARIO PARA DOCENTES: %1").arg(nombre.toUpper()),
                        kCuerpo);
        hoja.combinar(fila + 2, 1, fila + 2, 3);
        hoja.ponerTexto(fila + 2, 4,
                        QStringLiteral("SECCION GUIA: %1")
                            .arg(detalleMasFrecuente(schedule, g, filas, false)),
                        kCuerpoCentrado);
        hoja.combinar(fila + 2, 4, fila + 2, 5);
        hoja.ponerTexto(fila + 2, 6, QStringLiteral("AULA:"), kCuerpo);
        hoja.combinar(fila + 2, 6, fila + 2, 7);
        hoja.anadirFila(fila + 2, 28);

        int cursor = fila + 4; // una fila en blanco antes de la rejilla
        hoja.anadirFila(cursor - 1, 10);
        cursor = escribirBloqueRejilla(hoja, cursor, schedule, g, filas, true);
        cursor += 1; // rejilla → distribución: una sola fila en blanco
        hoja.anadirFila(cursor - 1, 10);
        cursor = escribirDistribucion(hoja, cursor,
                                      distribuir(schedule, g, filas, true), true);

        hojas.append(hoja);
    }

    return construirLibro(datos, QStringLiteral("Horario Docente"), hojas, nombresHojas);
}

QByteArray construirLibroEstudiantes(const QJsonObject& datos, QString* error)
{
    if (error) error->clear();
    QVector<ConstructorHoja> hojas;
    QStringList nombresHojas;
    const QJsonArray years = datos.value(QStringLiteral("years")).toArray();
    const ScheduleModel::GridSpec g = ScheduleModel::parseGrid(datos);

    struct Pendiente {
        ScheduleModel::Ref ref;
        QJsonObject schedule;
        QString seccion;
        QString anio;
    };
    QVector<Pendiente> pendientes;
    for (int yi = 0; yi < years.size(); ++yi) {
        const QJsonObject y = years.at(yi).toObject();
        const QJsonArray secciones = y.value(QStringLiteral("sections")).toArray();
        for (int si = 0; si < secciones.size(); ++si) {
            const QJsonObject s = secciones.at(si).toObject();
            ScheduleModel::Ref ref;
            ref.kind = ScheduleModel::OwnerKind::Section;
            ref.yearIndex = yi;
            ref.sectionIndex = si;
            ref.name = textoNoVacio(s.value(QStringLiteral("name")).toString());
            Pendiente p;
            p.ref = ref;
            p.schedule = s.value(QStringLiteral("schedule")).toObject();
            p.seccion = seccionCorta(ref.name);
            const int anio = y.value(QStringLiteral("year")).toInt(0);
            p.anio = anio > 0 ? QStringLiteral("%1°").arg(anio)
                              : textoNoVacio(y.value(QStringLiteral("name")).toString(),
                                             QStringLiteral("—"));
            pendientes.append(p);
        }
    }

    for (int i = 0; i < pendientes.size(); ++i) {
        ConstructorHoja hoja;
        int fila = 1;
        const Pendiente& p = pendientes.at(i);
        nombresHojas.append(QStringLiteral("%1 %2").arg(p.anio, p.seccion).trimmed());
        const QVector<ScheduleModel::RowDef> filas = ScheduleModel::rowsFor(datos, p.ref);

        hoja.ponerTexto(fila, 1, QStringLiteral("LICEO NACIONAL ROBERT SERRA – OD-19090701"),
                        kTitulo);
        hoja.combinar(fila, 1, fila, kColumnas);
        hoja.anadirFila(fila, 22);
        hoja.ponerTexto(fila + 1, 1, QStringLiteral("AÑO ESCOLAR 2026-2027"), kSubtitulo);
        hoja.combinar(fila + 1, 1, fila + 1, kColumnas);
        hoja.anadirFila(fila + 1, 18);
        hoja.ponerTexto(fila + 2, 1, QStringLiteral("HORARIO PARA ESTUDIANTES"), kSubtitulo);
        hoja.combinar(fila + 2, 1, fila + 2, kColumnas);
        hoja.anadirFila(fila + 2, 18);
        hoja.ponerTexto(fila + 3, 1,
                        QStringLiteral("PROF GUIA: %1")
                            .arg(detalleMasFrecuente(p.schedule, g, filas, true)),
                        kCuerpo);
        hoja.combinar(fila + 3, 1, fila + 3, 3);
        hoja.ponerTexto(fila + 3, 4, QStringLiteral("AÑO: %1").arg(p.anio),
                        kCuerpoCentrado);
        hoja.ponerTexto(fila + 3, 5, QStringLiteral("SECCION: %1").arg(p.seccion),
                        kCuerpoCentrado);
        hoja.ponerTexto(fila + 3, 6, QStringLiteral("AULA:"), kCuerpo);
        hoja.combinar(fila + 3, 6, fila + 3, 7);
        hoja.anadirFila(fila + 3, 30);

        int cursor = fila + 5; // una fila en blanco antes de la rejilla
        hoja.anadirFila(cursor - 1, 10);
        cursor = escribirBloqueRejilla(hoja, cursor, p.schedule, g, filas, false);
        cursor += 1;
        hoja.anadirFila(cursor - 1, 10);
        cursor = escribirDistribucion(hoja, cursor,
                                      distribuir(p.schedule, g, filas, false), false);

        hojas.append(hoja);
    }

    return construirLibro(datos, QStringLiteral("Horario Estudiantes"), hojas, nombresHojas);
}

bool escribirArchivo(const QString& ruta, const QByteArray& contenido, QString* error)
{
    const QString directorio = QFileInfo(ruta).absolutePath();
    if (!directorio.isEmpty() && !QDir().mkpath(directorio)) {
        if (error) *error = QStringLiteral("No se pudo crear el directorio: %1").arg(directorio);
        return false;
    }

    QFile archivo(ruta);
    if (!archivo.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("No se pudo crear el archivo: %1").arg(ruta);
        return false;
    }
    if (archivo.write(contenido) != contenido.size()) {
        if (error) *error = QStringLiteral("No se pudo escribir el archivo: %1").arg(ruta);
        return false;
    }
    archivo.close();
    return true;
}

Resultado exportarTodo(const QJsonObject& datos, const QString& directorio)
{
    Resultado r;
    r.rutaProfesores = QDir(directorio).filePath(QStringLiteral("Horarios_Profesores.xlsx"));
    r.rutaEstudiantes = QDir(directorio).filePath(QStringLiteral("Horarios_Estudiantes.xlsx"));

    QString errorProfesores;
    QString errorEstudiantes;
    const bool okProfesores = escribirArchivo(
        r.rutaProfesores, construirLibroProfesores(datos, &errorProfesores), &errorProfesores);
    const bool okEstudiantes = escribirArchivo(
        r.rutaEstudiantes, construirLibroEstudiantes(datos, &errorEstudiantes), &errorEstudiantes);

    r.ok = okProfesores && okEstudiantes;
    if (!okProfesores || !okEstudiantes) {
        QStringList errores;
        if (!okProfesores) errores.append(errorProfesores);
        if (!okEstudiantes) errores.append(errorEstudiantes);
        r.error = errores.join(QStringLiteral("\n"));
    }
    return r;
}

} // namespace ExportadorHorariosExcel
