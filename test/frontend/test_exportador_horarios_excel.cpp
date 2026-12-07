#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

#include "services/exportador_horarios_excel.hpp"

namespace {

quint16 leerU16(const QByteArray& datos, int pos)
{
    return static_cast<quint16>(static_cast<quint8>(datos.at(pos)))
         | static_cast<quint16>(static_cast<quint8>(datos.at(pos + 1))) << 8;
}

quint32 leerU32(const QByteArray& datos, int pos)
{
    quint32 v = 0;
    for (int i = 0; i < 4; ++i)
        v |= static_cast<quint32>(static_cast<quint8>(datos.at(pos + i))) << (8 * i);
    return v;
}

/** Lee las entradas del ZIP almacenado que genera el exportador. */
QMap<QString, QByteArray> entradasZip(const QByteArray& zip)
{
    QMap<QString, QByteArray> entradas;
    int pos = 0;
    while (pos + 30 <= zip.size() && leerU32(zip, pos) == 0x04034b50u) {
        const quint16 nombreLen = leerU16(zip, pos + 26);
        const quint16 extraLen = leerU16(zip, pos + 28);
        const quint32 tamano = leerU32(zip, pos + 18);
        const QString nombre = QString::fromUtf8(zip.constData() + pos + 30, nombreLen);
        entradas.insert(nombre, QByteArray(zip.constData() + pos + 30 + nombreLen + extraLen,
                                            static_cast<int>(tamano)));
        pos += 30 + nombreLen + extraLen + static_cast<int>(tamano);
    }
    return entradas;
}

QJsonObject bloque(const QString& materia, const QString& profesor,
                   const QString& curso)
{
    QJsonObject b;
    b.insert(QStringLiteral("materia"), materia);
    b.insert(QStringLiteral("profesor"), profesor);
    b.insert(QStringLiteral("curso"), curso);
    b.insert(QStringLiteral("aula"), QStringLiteral("Aula 1"));
    return b;
}

QJsonObject documento()
{
    QJsonObject turno;
    turno.insert(QStringLiteral("nombre"), QStringLiteral("Mañana"));
    turno.insert(QStringLiteral("inicio"), QStringLiteral("07:00"));
    QJsonArray franjas;
    for (int i = 0; i < 4; ++i) franjas.append(i);
    turno.insert(QStringLiteral("slot"), franjas);
    QJsonArray turnos;
    turnos.append(turno);

    QJsonObject receso;
    receso.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    receso.insert(QStringLiteral("nombre"), QStringLiteral("Receso"));
    receso.insert(QStringLiteral("despues_de_slot"), 2);
    receso.insert(QStringLiteral("duracion"), 10);
    QJsonArray recesos;
    recesos.append(receso);

    QJsonObject cuadricula;
    cuadricula.insert(QStringLiteral("duracion_minutos"), 40);
    cuadricula.insert(QStringLiteral("num_dias"), 5);
    cuadricula.insert(QStringLiteral("num_slots_dia"), 4);
    cuadricula.insert(QStringLiteral("turnos"), turnos);
    cuadricula.insert(QStringLiteral("recesos"), recesos);

    QJsonObject horarioA;
    QJsonObject lunesA;
    lunesA.insert(QStringLiteral("0"), bloque(QStringLiteral("Matemáticas"),
                                              QStringLiteral("Ana"), QStringLiteral("1A")));
    lunesA.insert(QStringLiteral("1"), bloque(QStringLiteral("Matemáticas"),
                                              QStringLiteral("Ana"), QStringLiteral("1A")));
    lunesA.insert(QStringLiteral("2"), bloque(QStringLiteral("Historia"),
                                              QStringLiteral("Ana"), QStringLiteral("2B")));
    horarioA.insert(QStringLiteral("1"), lunesA);
    QJsonObject martesA;
    martesA.insert(QStringLiteral("3"), bloque(QStringLiteral("Geografía, Historia y Ciudadanía 1º"),
                                               QStringLiteral("Ana"), QStringLiteral("2B")));
    horarioA.insert(QStringLiteral("2"), martesA);

    QJsonObject horarioB;
    QJsonObject lunesB;
    lunesB.insert(QStringLiteral("0"), bloque(QStringLiteral("Participación en Grupos de Creación, Recreación y Producción 1º"),
                                              QStringLiteral("Luis"), QStringLiteral("3C")));
    horarioB.insert(QStringLiteral("1"), lunesB);

    QJsonArray teachers;
    QJsonObject t1;
    t1.insert(QStringLiteral("name"), QStringLiteral("Ana"));
    t1.insert(QStringLiteral("schedule"), horarioA);
    QJsonObject t2;
    t2.insert(QStringLiteral("name"), QStringLiteral("Luis"));
    t2.insert(QStringLiteral("schedule"), horarioB);
    teachers.append(t1);
    teachers.append(t2);

    QJsonArray secciones;
    QJsonObject s1;
    s1.insert(QStringLiteral("name"), QStringLiteral("1° Año A"));
    s1.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    s1.insert(QStringLiteral("schedule"), horarioA);
    QJsonObject s2;
    s2.insert(QStringLiteral("name"), QStringLiteral("1° Año B"));
    s2.insert(QStringLiteral("turno"), QStringLiteral("Mañana"));
    s2.insert(QStringLiteral("schedule"), horarioB);
    secciones.append(s1);
    secciones.append(s2);

    QJsonObject anio;
    anio.insert(QStringLiteral("year"), 1);
    anio.insert(QStringLiteral("name"), QStringLiteral("1° Año"));
    anio.insert(QStringLiteral("sections"), secciones);
    QJsonArray years;
    years.append(anio);

    QJsonObject doc;
    doc.insert(QStringLiteral("_cuadricula"), cuadricula);
    doc.insert(QStringLiteral("teachers"), teachers);
    doc.insert(QStringLiteral("years"), years);
    return doc;
}

} // namespace

class TestExportadorHorariosExcel : public QObject
{
    Q_OBJECT

private slots:
    void generaDosLibrosConTodosLosHorariosApilados()
    {
        const QJsonObject doc = documento();
        const QByteArray profesores =
            ExportadorHorariosExcel::construirLibroProfesores(doc);
        const QByteArray estudiantes =
            ExportadorHorariosExcel::construirLibroEstudiantes(doc);

        QVERIFY2(leerU32(profesores, 0) == 0x04034b50u, "El libro de profesores no es ZIP");
        QVERIFY2(leerU32(estudiantes, 0) == 0x04034b50u, "El libro de estudiantes no es ZIP");

        const auto entradasProf = entradasZip(profesores);
        const auto entradasEst = entradasZip(estudiantes);
        QVERIFY2(entradasProf.contains(QStringLiteral("xl/worksheets/sheet1.xml")),
                 "Falta la hoja de profesores");
        QVERIFY2(entradasEst.contains(QStringLiteral("xl/worksheets/sheet1.xml")),
                 "Falta la hoja de estudiantes");
        QVERIFY2(entradasProf.contains(QStringLiteral("xl/styles.xml")),
                 "Faltan los estilos");

        for (auto it = entradasProf.constBegin(); it != entradasProf.constEnd(); ++it) {
            if (!it.key().endsWith(QStringLiteral(".xml")) && it.key() != QStringLiteral("[Content_Types].xml"))
                continue;
            QXmlStreamReader xml(it.value());
            while (!xml.atEnd() && !xml.hasError())
                xml.readNext();
            QVERIFY2(!xml.hasError(),
                     qPrintable(QStringLiteral("XML malformado en %1: %2")
                                    .arg(it.key(), xml.errorString())));
        }

        const QByteArray bytesHojaProf =
            entradasProf.value(QStringLiteral("xl/worksheets/sheet1.xml"));
        const QByteArray bytesHojaEst =
            entradasEst.value(QStringLiteral("xl/worksheets/sheet1.xml"));
        const QString hojaProf = QString::fromUtf8(bytesHojaProf);
        const QString hojaEst = QString::fromUtf8(bytesHojaEst);
        QVERIFY2(entradasProf.contains(QStringLiteral("xl/worksheets/sheet2.xml")),
                 "Cada docente debe tener su propia hoja");
        QVERIFY2(entradasEst.contains(QStringLiteral("xl/worksheets/sheet2.xml")),
                 "Cada sección debe tener su propia hoja");
        const QString hojaProf2 = QString::fromUtf8(
            entradasProf.value(QStringLiteral("xl/worksheets/sheet2.xml")));
        const QString hojaEst2 = QString::fromUtf8(
            entradasEst.value(QStringLiteral("xl/worksheets/sheet2.xml")));
        const QString estilos = QString::fromUtf8(entradasProf.value(QStringLiteral("xl/styles.xml")));
        const QString libroProf = QString::fromUtf8(entradasProf.value(QStringLiteral("xl/workbook.xml")));
        const QString libroEst = QString::fromUtf8(entradasEst.value(QStringLiteral("xl/workbook.xml")));

        QCOMPARE(hojaProf.count(QStringLiteral("HORARIO PARA DOCENTES:")), 1);
        QCOMPARE(hojaProf2.count(QStringLiteral("HORARIO PARA DOCENTES:")), 1);
        QCOMPARE(hojaProf.count(QStringLiteral("DISTRIBUCION DE HORAS")), 1);
        QCOMPARE(hojaProf.count(QStringLiteral("SUM(F")), 1);
        QCOMPARE(hojaEst.count(QStringLiteral("HORARIO PARA ESTUDIANTES")), 1);
        QCOMPARE(hojaEst2.count(QStringLiteral("HORARIO PARA ESTUDIANTES")), 1);
        QCOMPARE(hojaEst.count(QStringLiteral("DISTRIBUCION DE HORAS")), 1);
        QVERIFY2(hojaProf.contains(QStringLiteral("LUNES")), "Faltan los días");
        QVERIFY2(hojaProf.contains(QStringLiteral("RECESO")), "Falta el receso");
        QVERIFY2(hojaProf.contains(QStringLiteral("Matemáticas")), "Falta la materia con acento");
        QVERIFY2(hojaProf.contains(QStringLiteral("C6:C7")),
                 "La clase de dos franjas debe quedar combinada verticalmente");
        QVERIFY2(hojaProf.contains(QStringLiteral("SECCION GUIA:")),
                 "Falta la sección guía del docente");
        QVERIFY2(hojaEst.contains(QStringLiteral("SECCION: A")), "Falta la sección corta");
        QVERIFY2(hojaEst.contains(QStringLiteral("AÑO: 1°")), "Falta el año en la cabecera del estudiante");

        // Un solo borde fino completo para toda la tabla; sin bordes parciales.
        QVERIFY2(estilos.contains(QStringLiteral("<borders count=\"2\">")),
                 "Debe haber un único borde de tabla completo");
        QVERIFY2(!estilos.contains(QStringLiteral("borderId=\"4\"")),
                 "Quedó un borde parcial en los estilos");
        QVERIFY2(estilos.contains(QStringLiteral("applyBorder=\"1\"")),
                 "Los estilos de tabla deben aplicar el borde");
        QVERIFY2(hojaProf.contains(QStringLiteral("<col min=\"3\" max=\"5\" width=\"20\"")),
                 "Falta holgura en las columnas de DOCENTE/TOTAL");

        // wrapText con altura calculada por número de líneas.
        QVERIFY2(hojaProf.contains(QStringLiteral("ht=\"42\"")),
                 "El texto largo del docente no recibió suficientes líneas");
        QVERIFY2(hojaEst2.contains(QStringLiteral("ht=\"54\"")),
                 "El texto largo del estudiante no recibió suficientes líneas");

        // Configura el PDF: una hoja por horario, ajustada a una sola página.
        QVERIFY2(hojaProf.contains(QStringLiteral("<sheetPr><pageSetUpPr fitToPage=\"1\"/></sheetPr>")),
                 "No se activó el ajuste a página");
        QVERIFY2(hojaProf.contains(QStringLiteral("fitToWidth=\"1\" fitToHeight=\"1\"")),
                 "La hoja no se ajusta completamente a la página");
        QVERIFY2(!hojaProf.contains(QStringLiteral("<brk ")),
                 "No deben existir saltos manuales dentro de una hoja");
        QCOMPARE(libroProf.count(QStringLiteral("_xlnm.Print_Area")), 2);
        QCOMPARE(libroProf.count(QStringLiteral("$A$1:$G")), 2);
        QVERIFY2(libroProf.contains(QStringLiteral("name=\"Ana\"")),
                 "Falta la hoja del primer docente");
        QVERIFY2(libroProf.contains(QStringLiteral("name=\"Luis\"")),
                 "Falta la hoja del segundo docente");
        QVERIFY2(libroEst.contains(QStringLiteral("name=\"1° A\"")),
                 "Falta la hoja del primer curso");
        QVERIFY2(libroEst.contains(QStringLiteral("name=\"1° B\"")),
                 "Falta la hoja del segundo curso");
    }

    void nombresDeHojaUnicosYSaneados()
    {
        QJsonObject doc = documento();
        QJsonArray teachers = doc.value(QStringLiteral("teachers")).toArray();
        for (int i = 0; i < teachers.size(); ++i) {
            QJsonObject t = teachers.at(i).toObject();
            t.insert(QStringLiteral("name"), QStringLiteral("Ana/B"));
            teachers[i] = t;
        }
        doc.insert(QStringLiteral("teachers"), teachers);

        const auto entradas = entradasZip(
            ExportadorHorariosExcel::construirLibroProfesores(doc));
        const QString libro =
            QString::fromUtf8(entradas.value(QStringLiteral("xl/workbook.xml")));
        QVERIFY2(libro.contains(QStringLiteral("name=\"Ana-B\"")),
                 qPrintable(libro));
        QVERIFY2(libro.contains(QStringLiteral("name=\"Ana-B (2)\"")),
                 qPrintable(libro));
    }

    void nombresDeHojaLargosSeRecortan()
    {
        QJsonObject doc = documento();
        const QString largo = QString(40, QLatin1Char('X'));
        QJsonArray teachers = doc.value(QStringLiteral("teachers")).toArray();
        QJsonObject t = teachers.at(0).toObject();
        t.insert(QStringLiteral("name"), largo);
        teachers[0] = t;
        doc.insert(QStringLiteral("teachers"), teachers);

        const auto entradas = entradasZip(
            ExportadorHorariosExcel::construirLibroProfesores(doc));
        const QString libro =
            QString::fromUtf8(entradas.value(QStringLiteral("xl/workbook.xml")));
        QVERIFY2(libro.contains(QStringLiteral("name=\"%1\"").arg(largo.left(31))),
                 qPrintable(libro));
    }

    void escribeDosArchivosEnLaCarpetaElegida()
    {
        QTemporaryDir dir;
        QVERIFY2(dir.isValid(), "No se pudo crear la carpeta temporal");

        const ExportadorHorariosExcel::Resultado r =
            ExportadorHorariosExcel::exportarTodo(documento(), dir.path());
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY2(QFile::exists(r.rutaProfesores), "No se creó Horarios_Profesores.xlsx");
        QVERIFY2(QFile::exists(r.rutaEstudiantes), "No se creó Horarios_Estudiantes.xlsx");
        QVERIFY2(QFileInfo(r.rutaProfesores).size() > 100, "El archivo de profesores está vacío");
        QVERIFY2(QFileInfo(r.rutaEstudiantes).size() > 100, "El archivo de estudiantes está vacío");
        QCOMPARE(QFileInfo(r.rutaProfesores).fileName(), QStringLiteral("Horarios_Profesores.xlsx"));
        QCOMPARE(QFileInfo(r.rutaEstudiantes).fileName(), QStringLiteral("Horarios_Estudiantes.xlsx"));
    }
};

QTEST_MAIN(TestExportadorHorariosExcel)
#include "test_exportador_horarios_excel.moc"
