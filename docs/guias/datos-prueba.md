# Seed de pruebas (solo tests)

> El sembrador del centro (spec 017) **ya no se distribuye ni se ejecuta contra la base de la
> aplicación**. Vive en `src/seed/` como **fixture de tests**: solo se compila con
> `BUILD_TESTING=ON` y cada test lo aplica sobre un `QTemporaryDir` que se elimina al terminar.
>
> La base real de la app (`%APPDATA%\LiceoRobertSerra\GestorHorarios\gestor_horarios.db`) nace
> **vacía** y los datos se ingresan manualmente desde la interfaz.

---

## 1. Qué se conserva

| Elemento | Para qué |
|---|---|
| `src/seed/src/perfil.cpp` | Perfil del centro (planes, cursos, aulas, materias, matrícula). |
| `src/seed/src/docentes.cpp` | Plantilla de docentes con identidad ficticia (`P001`…`P033`). |
| `src/seed/src/sembrador.cpp` | Aplicador transaccional usado por los tests. |
| `test/backend/test_seed_perfil.cpp` | Coherencia del perfil. |
| `test/backend/test_seed_aplicacion.cpp` | Aplicación y reemplazo sobre base temporal. |
| `test/frontend/test_entrada_seed.cpp` | Composición y validación de la entrada (sin resolver). |
| `test/frontend/test_selector_generacion.cpp` | Selectores de la vista de generación. |
| `test/frontend/test_solver_centro_real.cpp` | Aceptación lenta: siembra, compone y resuelve. |

## 2. Qué se retiró

- El ejecutable `gestor-horarios-seed` y la opción `BUILD_SEED`.
- El paquete de demostración (`GESTOR_PACK_DEMO`, `datos-demo/`, `Instalar-datos-demo.bat`,
  `LEEME-DATOS-DEMO.txt`).
- Los presets de ejemplo del repositorio (`config/Solver.json`, `test/data/preset-1.0.json`).
- La copia automática de horarios de ejemplo en la carpeta de la app.
- La guía de frontend del conjunto (`datos-prueba-frontend.md`).

## 3. Cómo correr los tests del seed

Con el preset completo en Release:

```bash
cmake --preset full-release
cmake --build --preset full-release --parallel
ctest --preset full-release -R "test_seed_perfil|test_seed_aplicacion|test_entrada_seed|test_selector_generacion"
```

El test lento del centro real (etiqueta `slow`) se ejecuta aparte:

```bash
ctest --preset slow-release
```

Cada test crea su propia base en un directorio temporal; **no toca `%APPDATA%`** ni deja archivos
fuera del directorio de build.

## 4. Recuentos del conjunto (referencia de los tests)

2 planes (31059/31060), 85 materias, 95 cargas, 24 cursos con turno, 13 aulas (12 + cancha),
33 docentes, 272 asignaciones, 165 disponibilidades, 876 clases (96 de Educación Física) y
matrícula 889. El test lento verifica además desvío 0, bloques de uno 0, huecos no finales 0 y
0 pares cruzados en la cancha, por debajo de 300 s.
