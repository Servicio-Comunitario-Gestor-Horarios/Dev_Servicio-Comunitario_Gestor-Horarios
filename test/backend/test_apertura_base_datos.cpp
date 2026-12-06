#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

#include <backend/database/apertura_base_datos.hpp>
#include <backend/database/version_esquema.hpp>

using AperturaBaseDatos::Estado;
using AperturaBaseDatos::Opciones;
using AperturaBaseDatos::Resultado;

/// Tests de la apertura con esquema único: crear o abrir, o fallar sin migrar (RF-6).
class TestAperturaBaseDatos : public QObject
{
    Q_OBJECT

private:
    int m_contadorConexiones = 0;

    QSqlDatabase abrirBase(const QString& ruta)
    {
        const QString nombre = QStringLiteral("test_apertura_%1").arg(++m_contadorConexiones);
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), nombre);
        db.setDatabaseName(ruta);
        db.open();
        return db;
    }

    void cerrarBase(QSqlDatabase& db)
    {
        const QString nombre = db.connectionName();
        if (db.isOpen())
            db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(nombre);
    }

    /// Crea una base con el esquema único y, si se indica, fija otra versión.
    void crearBaseConEsquema(const QString& ruta, int version)
    {
        QSqlDatabase db = abrirBase(ruta);
        QVERIFY(VersionEsquema::crearEsquema(db));
        if (version != VersionEsquema::VERSION_ESQUEMA_ACTUAL)
            QVERIFY(VersionEsquema::fijarVersionEsquema(db, version));
        cerrarBase(db);
    }

    int leerVersion(const QString& ruta)
    {
        QSqlDatabase db = abrirBase(ruta);
        const int version = VersionEsquema::leerVersionEsquema(db);
        cerrarBase(db);
        return version;
    }

    bool tablaExiste(const QString& ruta, const QString& tabla)
    {
        QSqlDatabase db = abrirBase(ruta);
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT name FROM sqlite_master "
                                     "WHERE type='table' AND name=:nombre"));
        query.bindValue(QStringLiteral(":nombre"), tabla);
        const bool existe = query.exec() && query.next();
        cerrarBase(db);
        return existe;
    }

    /// Añade una tabla retirada a una base ya creada.
    void crearTablaRetirada(const QString& ruta)
    {
        QSqlDatabase db = abrirBase(ruta);
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Curso_Materia (id INTEGER)")));
        cerrarBase(db);
    }

    /// Sustituye `Cursos` por el esquema anterior a la spec 004 (nombre,
    /// aula_fija, num_estudiantes, codigo_plan), como el de las bases creadas
    /// antes del cambio de modelo de dominio.
    void reemplazarCursosPorEsquemaAnterior(const QString& ruta)
    {
        QSqlDatabase db = abrirBase(ruta);
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("DROP TABLE Cursos")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Cursos ("
                                          "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                                          "nombre TEXT NOT NULL,"
                                          "turno TEXT,"
                                          "aula_fija INTEGER,"
                                          "num_estudiantes INTEGER,"
                                          "codigo_plan TEXT,"
                                          "fecha_creacion TEXT,"
                                          "fecha_modificacion TEXT)")));
        cerrarBase(db);
    }

private slots:

    void abrir_inexistente_creaEsquemaYVersion()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("nueva.db");
        QVERIFY(!QFile::exists(ruta));

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::OkCreada);
        QVERIFY(resultado.ok());
        QVERIFY(QFile::exists(ruta));
        QCOMPARE(leerVersion(ruta), VersionEsquema::VERSION_ESQUEMA_ACTUAL);
        QVERIFY(tablaExiste(ruta, QStringLiteral("Cursos")));
        QVERIFY(!tablaExiste(ruta, QStringLiteral("Curso_Materia")));
    }

    void abrir_versionYCatalogoCorrectos_abre()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("actual.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_ACTUAL);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::OkAbierta);
        QVERIFY(resultado.ok());
    }

    void abrir_versionAusente_fallaEsquema()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("ausente.db");
        crearBaseConEsquema(ruta, 0);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        QVERIFY(!resultado.detalle.isEmpty());
    }

    void abrir_versionMigrable_migraYFijaLaVersionActual()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("migrable.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_MIGRABLE);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::OkMigrada);
        QVERIFY(resultado.ok());
        QVERIFY(!resultado.rutaRespaldo.isEmpty());
        QVERIFY(QFile::exists(resultado.rutaRespaldo));
        QCOMPARE(leerVersion(ruta), VersionEsquema::VERSION_ESQUEMA_ACTUAL);
    }

    void abrir_migrable_sinRespaldo_fallaSinTocarLaBase()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("sin_respaldo.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_MIGRABLE);

        Opciones opciones;
        opciones.respaldar = [](QSqlDatabase&, const QString&, QString* error) {
            if (error)
                *error = QStringLiteral("sin espacio para el respaldo");
            return false;
        };

        const Resultado resultado = AperturaBaseDatos::abrir(ruta, opciones);

        QCOMPARE(resultado.estado, Estado::FalloRespaldo);
        QVERIFY(!resultado.ok());
        QVERIFY(resultado.detalle.contains(QStringLiteral("sin espacio para el respaldo")));
        QCOMPARE(leerVersion(ruta), VersionEsquema::VERSION_ESQUEMA_MIGRABLE);
    }

    void abrir_migrable_conMigracionFallida_conservaLaVersion()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("migracion_fallida.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_MIGRABLE);

        Opciones opciones;
        opciones.respaldar = [](QSqlDatabase&, const QString&, QString*) {
            return true;
        };
        opciones.migrar = [](QSqlDatabase&, int) {
            return false;
        };

        const Resultado resultado = AperturaBaseDatos::abrir(ruta, opciones);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        QCOMPARE(leerVersion(ruta), VersionEsquema::VERSION_ESQUEMA_MIGRABLE);
    }

    void abrir_baseV4_fallaEsquemaSinMigrarNiBorrar()
    {
        // La spec 012 sube el esquema a v5 (preferencias del docente). Una base con la
        // marca 4 se rechaza al abrir, sin migrar, sin borrar datos y sin tocar la marca.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("v4.db"));
        crearBaseConEsquema(ruta, 4);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        QVERIFY(resultado.detalle.contains(QStringLiteral("4")));
        QCOMPARE(leerVersion(ruta), 4); // la marca del archivo no se reescribe
    }

    void abrir_baseV3_fallaEsquemaSinMigrarNiBorrar()
    {
        // La spec 011 sube el esquema a v4 (configuración global de la hora
        // académica). La política de la 009 sigue: una base con la marca 3 se
        // rechaza al abrir, sin migrar, sin borrar datos y sin tocar la marca.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("v3.db");
        crearBaseConEsquema(ruta, 3);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        QVERIFY(resultado.detalle.contains(QStringLiteral("3")));
        QCOMPARE(leerVersion(ruta), 3); // la marca del archivo no se reescribe
    }

    void abrir_versionPosterior_fallaEsquema()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("posterior.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_ACTUAL + 1);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
    }

    void abrir_catalogoNoEsperado_fallaEsquema()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("catalogo.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_ACTUAL);
        crearTablaRetirada(ruta); // Curso_Materia sobra

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        // La causa esquema califica el respaldo: debe ser de la versión vigente.
        QVERIFY(resultado.detalle.contains(
            QStringLiteral("restaurar un respaldo de la versión vigente")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("crear una base nueva")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("Curso_Materia")));
    }

    void abrir_versionAnterior_detallaAmbasVersiones()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("anterior.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_MIGRABLE - 1);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        // El detalle nombra la versión del archivo, la esperada y la migrable (RNF-1).
        QVERIFY(resultado.detalle.contains(
            QString::number(VersionEsquema::VERSION_ESQUEMA_MIGRABLE - 1)));
        QVERIFY(resultado.detalle.contains(QString::number(VersionEsquema::VERSION_ESQUEMA_ACTUAL)));
        QVERIFY(resultado.detalle.contains(QString::number(VersionEsquema::VERSION_ESQUEMA_MIGRABLE)));
        // La causa versión ofrece crear una base nueva.
        QVERIFY(resultado.detalle.contains(QStringLiteral("cree una base nueva")));
    }

    void abrir_catalogoViejoConMarcaActual_detallaElMotivo()
    {
        // Reproduce el incidente real (2026-10-17): una base creada con el DDL
        // anterior de `Cursos` (nombre/aula_fija) y la tabla retirada
        // Curso_Materia, pero con la marca de versión ya actual: la versión
        // coincide y solo el catálogo la rechaza. El detalle debe nombrar
        // exactamente lo que no cuadra para poder diagnosticarlo sin leer código.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("viejo.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_ACTUAL);
        reemplazarCursosPorEsquemaAnterior(ruta);
        crearTablaRetirada(ruta);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        QVERIFY(!resultado.ok());
        // Columnas nuevas que faltan en `Cursos`...
        QVERIFY(resultado.detalle.contains(QStringLiteral("anio")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("aula")));
        // ...y tabla retirada que sobra.
        QVERIFY(resultado.detalle.contains(QStringLiteral("Curso_Materia")));
        // No se migra ni se borran datos: la tabla retirada sigue ahí.
        QVERIFY(tablaExiste(ruta, QStringLiteral("Curso_Materia")));
    }

    void abrir_falloEsquema_noBorraNiMigra()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("conserva.db");
        crearBaseConEsquema(ruta, VersionEsquema::VERSION_ESQUEMA_ACTUAL - 1);
        crearTablaRetirada(ruta);

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloEsquema);
        // No se migra ni se borran datos: la versión y la tabla siguen ahí.
        QCOMPARE(leerVersion(ruta), VersionEsquema::VERSION_ESQUEMA_ACTUAL - 1);
        QVERIFY(tablaExiste(ruta, QStringLiteral("Curso_Materia")));
    }

    void abrir_rutaVacia_fallaApertura()
    {
        const Resultado resultado = AperturaBaseDatos::abrir(QString());
        QCOMPARE(resultado.estado, Estado::FalloApertura);
        QVERIFY(!resultado.ok());
    }

    void abrir_falloDeCreacion_explicaQueNoQuedaEsquemaParcial()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath(QStringLiteral("fallo_creacion.db"));

        // Fuerza el fallo de creación sin depender del DDL: el detalle debe explicar que no
        // quedó esquema parcial y que el archivo puede descartarse y crearse de nuevo.
        Opciones opciones;
        opciones.crear = [](QSqlDatabase&) { return false; };

        const Resultado resultado = AperturaBaseDatos::abrir(ruta, opciones);

        QCOMPARE(resultado.estado, Estado::FalloApertura);
        QVERIFY(!resultado.ok());
        QVERIFY(resultado.detalle.contains(QStringLiteral("no quedó esquema parcial")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("descartarse")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("crearse de nuevo")));
        QVERIFY(resultado.detalle.contains(QStringLiteral("respaldo")));
    }

    void abrir_noAbrible_mensajeSinTextoCrudoDeQt()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ruta = dir.filePath("sub/no_existe/base.db");

        const Resultado resultado = AperturaBaseDatos::abrir(ruta);

        QCOMPARE(resultado.estado, Estado::FalloApertura);
        QVERIFY(!resultado.detalle.isEmpty());
        QVERIFY(!resultado.detalle.contains(QStringLiteral("unable to"), Qt::CaseInsensitive));
        QVERIFY(!resultado.detalle.contains(QStringLiteral("no such"), Qt::CaseInsensitive));
    }
};

QTEST_MAIN(TestAperturaBaseDatos)
#include "test_apertura_base_datos.moc"
