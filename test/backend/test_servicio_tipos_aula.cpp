#include <QTest>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <memory>

#include <backend/database/DatabaseManager.hpp>
#include <backend/services/ServicioAula.hpp>
#include <backend/services/ServicioMaterias.hpp>
#include <backend/services/ServicioTiposAula.hpp>

/// Tests del catálogo de tipos de aula (RF-5): clave normalizada almacenada,
/// unicidad ASCII y acentuada, renombrado que propaga por referencia y borrado
/// rechazado mientras haya aulas o materias que lo usen.
class TestServicioTiposAula : public QObject {
    Q_OBJECT

private slots:
    void init() {
        m_tempDir.reset(new QTemporaryDir());
        QVERIFY(m_tempDir->isValid());

        m_dbManager.reset(new DatabaseManager());
        QVERIFY(m_dbManager->initialize(m_tempDir->filePath("test_tipos.db")));
        QVERIFY(m_dbManager->isInitialized());

        m_servicio.reset(new ServicioTiposAula(m_dbManager->database()));
    }

    void cleanup() {
        m_servicio.reset();
        m_dbManager->close();
        m_dbManager.reset();
        m_tempDir.reset();
    }

    // ─── claveTipo ──────────────────────────────────────────────────────────

    void claveTipo_normalizaRecorteYPlegado()
    {
        QCOMPARE(ServicioTiposAula::claveTipo(QStringLiteral("  Laboratorio  ")),
                 QStringLiteral("laboratorio"));
        QCOMPARE(ServicioTiposAula::claveTipo(QStringLiteral("FÍSICA")),
                 QStringLiteral("física"));
        QCOMPARE(ServicioTiposAula::claveTipo(QStringLiteral("   ")), QString());
        QCOMPARE(ServicioTiposAula::claveTipo(QString()), QString());
    }

    // ─── crearTipoAula ──────────────────────────────────────────────────────

    void crearTipoAula_exitoso()
    {
        const auto resultado = m_servicio->crearTipoAula(QStringLiteral("  Taller  "));

        QVERIFY(resultado.ok);
        QVERIFY(resultado.valor.id > 0);
        // El nombre visible se conserva (solo recortado); la clave se pliega.
        QCOMPARE(resultado.valor.nombre, QStringLiteral("Taller"));
        QCOMPARE(claveGuardada(resultado.valor.id), QStringLiteral("taller"));
    }

    void crearTipoAula_acentuada_guardaClavePlegada()
    {
        const auto resultado = m_servicio->crearTipoAula(QStringLiteral("Física"));

        QVERIFY(resultado.ok);
        QCOMPARE(resultado.valor.nombre, QStringLiteral("Física"));
        QCOMPARE(claveGuardada(resultado.valor.id), QStringLiteral("física"));
    }

    void crearTipoAula_nombreVacio_falla()
    {
        const auto vacio = m_servicio->crearTipoAula(QString());
        QVERIFY(!vacio.ok);
        QVERIFY(vacio.mensajeError.contains(QStringLiteral("no puede estar vacío")));

        const auto espacios = m_servicio->crearTipoAula(QStringLiteral("   "));
        QVERIFY(!espacios.ok);
        QVERIFY(espacios.mensajeError.contains(QStringLiteral("no puede estar vacío")));

        QCOMPARE(contarTipos(), 3); // los tres tipos básicos del esquema
    }

    void crearTipoAula_duplicadoDelGeneral_falla()
    {
        // El esquema ya deja el tipo general: el alta con su nombre falla por duplicado
        // (RF-2) y no inserta una segunda fila.
        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("Aula de estudio"));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 3);

        // La misma prohibición alcanza a otra grafía (clave normalizada idéntica).
        const auto otraGrafia = m_servicio->crearTipoAula(QStringLiteral("AULA DE ESTUDIO"));

        QVERIFY(!otraGrafia.ok);
        QVERIFY(otraGrafia.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 3);
    }

    void crearTipoAula_duplicadoExacto_falla()
    {
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Taller")).ok);

        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("Taller"));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 4);
    }

    void crearTipoAula_duplicadoSoloMayusculas_falla()
    {
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Taller")).ok);

        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("taller"));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 4);
    }

    void crearTipoAula_duplicadoAcentuado_falla()
    {
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Física")).ok);

        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("FÍSICA"));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 4);
    }

    void crearTipoAula_duplicadoConEspaciosExtremos_falla()
    {
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Taller")).ok);

        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("  taller  "));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 4);
    }

    void crearTipoAula_claveDirectaSinNormalizar_frena()
    {
        // Escritura directa en la tabla (sin pasar por el servicio): la clave
        // guardada no está normalizada, pero la comparación en memoria sí.
        QSqlQuery directa(m_dbManager->database());
        directa.prepare(QStringLiteral(
            "INSERT INTO TiposAula (nombre, clave) VALUES ('Taller', '  Taller ')"));
        QVERIFY(directa.exec());

        const auto duplicado = m_servicio->crearTipoAula(QStringLiteral("taller"));

        QVERIFY(!duplicado.ok);
        QVERIFY(duplicado.mensajeError.contains(QStringLiteral("Ya existe")));
        QCOMPARE(contarTipos(), 4);
    }

    // ─── listar / obtener ───────────────────────────────────────────────────

    void listarTiposAula_incluyeLosTiposBasicos()
    {
        const auto lista = m_servicio->listarTiposAula();

        QVERIFY(lista.ok);
        QCOMPARE(lista.valor.size(), 3);
        QCOMPARE(lista.valor[0].id, idTipoGeneral());
        QCOMPARE(lista.valor[0].nombre, QStringLiteral("Aula de estudio"));
        QCOMPARE(lista.valor[1].nombre, QStringLiteral("Cancha"));
        QCOMPARE(lista.valor[2].nombre, QStringLiteral("Laboratorio"));
    }

    void listarTiposAula_ordenadoPorNombre()
    {
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Taller")).ok);
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Zona")).ok);

        const auto lista = m_servicio->listarTiposAula();

        QVERIFY(lista.ok);
        QCOMPARE(lista.valor.size(), 5);
        QCOMPARE(lista.valor[0].nombre, QStringLiteral("Aula de estudio"));
        QCOMPARE(lista.valor[1].nombre, QStringLiteral("Cancha"));
        QCOMPARE(lista.valor[2].nombre, QStringLiteral("Laboratorio"));
        QCOMPARE(lista.valor[3].nombre, QStringLiteral("Taller"));
        QCOMPARE(lista.valor[4].nombre, QStringLiteral("Zona"));
    }

    void obtenerTipoAula_exitoso()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        const auto obtenido = m_servicio->obtenerTipoAula(creado.valor.id);

        QVERIFY(obtenido.ok);
        QCOMPARE(obtenido.valor.id, creado.valor.id);
        QCOMPARE(obtenido.valor.nombre, QStringLiteral("Taller"));
    }

    void obtenerTipoAula_inexistente_falla()
    {
        const auto resultado = m_servicio->obtenerTipoAula(9999);

        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("No se encontró")));
    }

    void obtenerTipoAula_idInvalido_falla()
    {
        QVERIFY(!m_servicio->obtenerTipoAula(0).ok);
        QVERIFY(!m_servicio->obtenerTipoAula(-3).ok);
    }

    // ─── renombrarTipoAula ──────────────────────────────────────────────────

    void renombrarTipoAula_exitoso()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        const auto renombrado = m_servicio->renombrarTipoAula(
            creado.valor.id, QStringLiteral("  Taller de Física  "));

        QVERIFY(renombrado.ok);
        QCOMPARE(renombrado.valor.id, creado.valor.id);
        QCOMPARE(renombrado.valor.nombre, QStringLiteral("Taller de Física"));
        QCOMPARE(claveGuardada(creado.valor.id), QStringLiteral("taller de física"));
        QCOMPARE(contarTipos(), 4);
    }

    void renombrarTipoAula_soloMayusculas_noDuplica()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        const auto renombrado = m_servicio->renombrarTipoAula(
            creado.valor.id, QStringLiteral("TALLER"));

        QVERIFY(renombrado.ok);
        QCOMPARE(renombrado.valor.id, creado.valor.id);
        QCOMPARE(renombrado.valor.nombre, QStringLiteral("TALLER"));
        QCOMPARE(claveGuardada(creado.valor.id), QStringLiteral("taller"));
        QCOMPARE(contarTipos(), 4);
    }

    void renombrarTipoAula_aOtraClaveExistente_falla()
    {
        const auto taller = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(taller.ok);
        QVERIFY(m_servicio->crearTipoAula(QStringLiteral("Física")).ok);

        const auto renombrado = m_servicio->renombrarTipoAula(
            taller.valor.id, QStringLiteral("FÍSICA"));

        QVERIFY(!renombrado.ok);
        QVERIFY(renombrado.mensajeError.contains(QStringLiteral("Ya existe")));

        // No se tocó nada: el nombre original sigue publicado.
        const auto original = m_servicio->obtenerTipoAula(taller.valor.id);
        QVERIFY(original.ok);
        QCOMPARE(original.valor.nombre, QStringLiteral("Taller"));
        QCOMPARE(contarTipos(), 5);
    }

    void renombrarTipoAula_nombreVacio_falla()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        const auto renombrado = m_servicio->renombrarTipoAula(creado.valor.id,
                                                             QStringLiteral("   "));

        QVERIFY(!renombrado.ok);
        QVERIFY(renombrado.mensajeError.contains(QStringLiteral("no puede estar vacío")));
        QCOMPARE(contarTipos(), 4);
    }

    void renombrarTipoAula_inexistente_falla()
    {
        const auto renombrado = m_servicio->renombrarTipoAula(9999, QStringLiteral("Taller"));

        QVERIFY(!renombrado.ok);
        QVERIFY(renombrado.mensajeError.contains(QStringLiteral("No se encontró")));
    }

    void renombrarTipoAula_idInvalido_falla()
    {
        QVERIFY(!m_servicio->renombrarTipoAula(0, QStringLiteral("Taller")).ok);
        QVERIFY(!m_servicio->renombrarTipoAula(-1, QStringLiteral("Taller")).ok);
    }

    void renombrarTipoAula_propagaAAulasYMaterias_sinReescribir()
    {
        // El general no se puede renombrar (T6): la propagación se prueba con un
        // tipo especializado.
        const auto tipo = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(tipo.ok);

        ServicioAula aulas(m_dbManager->database());
        ServicioMaterias materias(m_dbManager->database());

        const auto aula = aulas.crearAula(QStringLiteral("Aula 101"), 30,
                                          QStringLiteral("Edificio A"),
                                          QStringLiteral("Piso 1"), tipo.valor.id);
        QVERIFY(aula.ok);
        const auto materia = materias.crearMateria(QStringLiteral("Matemática"),
                                                   QStringLiteral("Álgebra"),
                                                   tipo.valor.id);
        QVERIFY(materia.ok);

        QVERIFY(m_servicio->renombrarTipoAula(tipo.valor.id,
                                              QStringLiteral("Taller de Física")).ok);

        const auto aulaDespues = aulas.obtenerAula(aula.valor.id);
        QVERIFY(aulaDespues.ok);
        QCOMPARE(aulaDespues.valor.idTipoAula, tipo.valor.id);
        QCOMPARE(aulaDespues.valor.tipoAula, QStringLiteral("Taller de Física"));
        // Los datos propios del aula no se reescriben.
        QCOMPARE(aulaDespues.valor.nombre, QStringLiteral("Aula 101"));
        QCOMPARE(aulaDespues.valor.capacidad, 30);
        QCOMPARE(aulaDespues.valor.edificio, QStringLiteral("Edificio A"));
        QCOMPARE(aulaDespues.valor.piso, QStringLiteral("Piso 1"));

        const auto materiaDespues = materias.obtenerMateria(materia.valor.id);
        QVERIFY(materiaDespues.ok);
        QCOMPARE(materiaDespues.valor.idTipoAula, tipo.valor.id);
        QCOMPARE(materiaDespues.valor.tipoAula, QStringLiteral("Taller de Física"));
        QCOMPARE(materiaDespues.valor.nombre, QStringLiteral("Matemática"));
        QCOMPARE(materiaDespues.valor.requisitos, QStringLiteral("Álgebra"));

        QCOMPARE(nombreDeLaFilaAula(aula.valor.id), QStringLiteral("Aula 101"));
        QCOMPARE(nombreDeLaFilaMateria(materia.valor.id), QStringLiteral("Matemática"));
    }

    // ─── eliminarTipoAula ───────────────────────────────────────────────────

    void eliminarTipoAula_libre_exitoso()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        const auto eliminado = m_servicio->eliminarTipoAula(creado.valor.id);

        QVERIFY(eliminado.ok);
        QVERIFY(eliminado.valor);
        QVERIFY(!m_servicio->obtenerTipoAula(creado.valor.id).ok);
        QCOMPARE(contarTipos(), 3);
    }

    void eliminarTipoAula_enUsoPorAula_falla()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        ServicioAula aulas(m_dbManager->database());
        QVERIFY(aulas.crearAula(QStringLiteral("Aula 101"), 30, QStringLiteral("Edificio A"),
                                QString(), creado.valor.id).ok);

        const auto eliminado = m_servicio->eliminarTipoAula(creado.valor.id);

        QVERIFY(!eliminado.ok);
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("en uso")));
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("Aula 101")));
        QCOMPARE(contarTipos(), 4);
    }

    void eliminarTipoAula_enUsoPorMateria_falla()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        ServicioMaterias materias(m_dbManager->database());
        QVERIFY(materias.crearMateria(QStringLiteral("Física"), QString(), creado.valor.id).ok);

        const auto eliminado = m_servicio->eliminarTipoAula(creado.valor.id);

        QVERIFY(!eliminado.ok);
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("en uso")));
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("Física")));
        QCOMPARE(contarTipos(), 4);
    }

    void eliminarTipoAula_especializadoEnUso_sigueListandoDependientes()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        ServicioAula aulas(m_dbManager->database());
        ServicioMaterias materias(m_dbManager->database());
        QVERIFY(aulas.crearAula(QStringLiteral("Aula 101"), 30, QString(), QString(),
                                creado.valor.id).ok);
        QVERIFY(materias.crearMateria(QStringLiteral("Matemática"), QString(),
                                      creado.valor.id).ok);

        const auto eliminado = m_servicio->eliminarTipoAula(creado.valor.id);

        QVERIFY(!eliminado.ok);
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("aulas")));
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("Aula 101")));
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("materias")));
        QVERIFY(eliminado.mensajeError.contains(QStringLiteral("Matemática")));
        QCOMPARE(contarTipos(), 4);
    }

    // ─── tipo general: protección del servicio (015 T6) ─────────────────────

    void eliminarTipoAula_general_fallaConPrioridad()
    {
        const int idGeneral = idTipoGeneral();
        QVERIFY(idGeneral > 0);

        // Sin dependientes: el motivo es «es el tipo general», no «en uso».
        const auto libre = m_servicio->eliminarTipoAula(idGeneral);
        QVERIFY(!libre.ok);
        QVERIFY(libre.mensajeError.contains(QStringLiteral("general")));
        QVERIFY(!libre.mensajeError.contains(QStringLiteral("en uso")));
        QCOMPARE(contarTipos(), 3);

        // Con dependientes: la prioridad se mantiene y no aparece la lista.
        ServicioAula aulas(m_dbManager->database());
        ServicioMaterias materias(m_dbManager->database());
        QVERIFY(aulas.crearAula(QStringLiteral("Aula 101"), 30, QString(), QString(),
                                idGeneral).ok);
        QVERIFY(materias.crearMateria(QStringLiteral("Matemática"), QString(),
                                      idGeneral).ok);

        const auto enUso = m_servicio->eliminarTipoAula(idGeneral);
        QVERIFY(!enUso.ok);
        QVERIFY(enUso.mensajeError.contains(QStringLiteral("general")));
        QVERIFY(!enUso.mensajeError.contains(QStringLiteral("en uso")));
        QVERIFY(!enUso.mensajeError.contains(QStringLiteral("Aula 101")));
        QVERIFY(!enUso.mensajeError.contains(QStringLiteral("Matemática")));
        QCOMPARE(contarTipos(), 3);
    }

    void renombrarTipoAula_general_fallaAunqueElNombreSeaElMismo()
    {
        const int idGeneral = idTipoGeneral();
        QVERIFY(idGeneral > 0);

        const auto resultado = m_servicio->renombrarTipoAula(
            idGeneral, QStringLiteral("Aula de estudio"));

        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("general")));
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("recibido")));
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("Aula de estudio")));
        QCOMPARE(claveGuardada(idGeneral), QStringLiteral("aula de estudio"));
    }

    void renombrarTipoAula_general_fallaConOtraGrafia()
    {
        const int idGeneral = idTipoGeneral();
        QVERIFY(idGeneral > 0);

        const auto resultado = m_servicio->renombrarTipoAula(
            idGeneral, QStringLiteral("AULA DE ESTUDIO"));

        QVERIFY(!resultado.ok);
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("general")));
        QVERIFY(resultado.mensajeError.contains(QStringLiteral("AULA DE ESTUDIO")));

        // La fila conserva el nombre visible original.
        const auto actual = m_servicio->obtenerTipoAula(idGeneral);
        QVERIFY(actual.ok);
        QCOMPARE(actual.valor.nombre, QStringLiteral("Aula de estudio"));
    }

    void eliminarTipoAula_trasBorrarDependientes_exitoso()
    {
        const auto creado = m_servicio->crearTipoAula(QStringLiteral("Taller"));
        QVERIFY(creado.ok);

        ServicioAula aulas(m_dbManager->database());
        const auto aula = aulas.crearAula(QStringLiteral("Taller 1"), 20, QString(), QString(),
                                          creado.valor.id);
        QVERIFY(aula.ok);
        QVERIFY(aulas.eliminarAula(aula.valor.id));

        QVERIFY(m_servicio->eliminarTipoAula(creado.valor.id).ok);
        QCOMPARE(contarTipos(), 3);
    }

    void eliminarTipoAula_inexistente_falla()
    {
        QVERIFY(!m_servicio->eliminarTipoAula(9999).ok);
    }

    void eliminarTipoAula_idInvalido_falla()
    {
        QVERIFY(!m_servicio->eliminarTipoAula(0).ok);
        QVERIFY(!m_servicio->eliminarTipoAula(-2).ok);
    }

private:
    /// Id de la fila del tipo general que deja el esquema en una base nueva (RF-1).
    int idTipoGeneral() const
    {
        QSqlQuery query(m_dbManager->database());
        if (!query.exec(QStringLiteral(
                "SELECT id FROM TiposAula WHERE clave = 'aula de estudio'"))
            || !query.next()) {
            return -1;
        }
        return query.value(0).toInt();
    }

    QString claveGuardada(int id) const
    {
        QSqlQuery query(m_dbManager->database());
        query.prepare(QStringLiteral("SELECT clave FROM TiposAula WHERE id = :id"));
        query.bindValue(QStringLiteral(":id"), id);
        if (!query.exec() || !query.next()) {
            return QString();
        }
        return query.value(0).toString();
    }

    int contarTipos() const
    {
        QSqlQuery query(m_dbManager->database());
        if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM TiposAula")) || !query.next()) {
            return -1;
        }
        return query.value(0).toInt();
    }

    QString nombreDeLaFilaAula(int id) const
    {
        QSqlQuery query(m_dbManager->database());
        query.prepare(QStringLiteral("SELECT nombre FROM Aulas WHERE id = :id"));
        query.bindValue(QStringLiteral(":id"), id);
        if (!query.exec() || !query.next()) {
            return QString();
        }
        return query.value(0).toString();
    }

    QString nombreDeLaFilaMateria(int id) const
    {
        QSqlQuery query(m_dbManager->database());
        query.prepare(QStringLiteral("SELECT nombre FROM Materias WHERE id = :id"));
        query.bindValue(QStringLiteral(":id"), id);
        if (!query.exec() || !query.next()) {
            return QString();
        }
        return query.value(0).toString();
    }

    std::unique_ptr<QTemporaryDir> m_tempDir;
    std::unique_ptr<DatabaseManager> m_dbManager;
    std::unique_ptr<ServicioTiposAula> m_servicio;
};

QTEST_MAIN(TestServicioTiposAula)
#include "test_servicio_tipos_aula.moc"
