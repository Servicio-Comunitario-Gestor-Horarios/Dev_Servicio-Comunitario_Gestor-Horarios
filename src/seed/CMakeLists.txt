# src/seed/CMakeLists.txt
# ===
# Módulo seed: el centro real del Liceo Nacional Robert Serra (2026/2027).
#
# **Fixture de tests**: solo se compila con `BUILD_TESTING=ON` y no produce
# ejecutable. Los tests lo aplican sobre un `QTemporaryDir` que se elimina al
# terminar; nunca toca la base de la aplicación.
#
# Biblioteca estática con el perfil del conjunto, la plantilla de docentes y el
# aplicador. No depende de OR-Tools ni de Qt Widgets: enlaza `datos` (que arrastra
# `backend` + Qt6 Core/Sql) para persistir el centro en la base.
#
# Dependencias:
#   - datos     → ciclo de vida de la base y fachada de dominios
#   - Qt6::Core → QString/QTime/QVector
#   - Qt6::Sql  → SQL (aplicador, 008-T5a)

add_library(seed STATIC)

target_sources(seed PRIVATE
				src/perfil.cpp
				src/docentes.cpp
				src/sembrador.cpp
				include/seed/perfil.hpp
				include/seed/docentes.hpp
				include/seed/sembrador.hpp
)

target_include_directories(seed PUBLIC
				${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(seed PUBLIC
				datos
				Qt6::Core
				Qt6::Sql
)

set_project_warnings(seed)

# No hay ejecutable `gestor-horarios-seed`: la seed dejó de ser una herramienta
# que puebla bases reales. `src/main.cpp` se retiró con el CLI; los tests enlazan
# directamente la biblioteca `seed`.
