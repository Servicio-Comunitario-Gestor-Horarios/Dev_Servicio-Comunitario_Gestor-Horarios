# Mensajes de validación del solver

Los errores de validación de la entrada del solver se muestran al usuario final **sin
códigos `V1:`…`V22:`**. Los códigos se conservan en el código y en el log interno
(`qWarning`) para diagnóstico, pero no forman parte del texto visible.

Cada mensaje debe explicar:

1. **Qué pasa**, nombrando curso, materia, plan, aula o docente reales.
2. **Por qué pasa**, con la condición concreta que falló.
3. **Qué hacer**, con una acción que el usuario pueda ejecutar en la interfaz.

## Catálogo de mensajes visibles

| Código interno | Situación | Texto orientativo |
|---|---|---|
| V1 | Versión o sección ausente en el preset | “La configuración no indica su versión. Debe ser la 2.0.” / “La configuración está incompleta: falta la sección «eventos».” |
| V2 | Evento o turno mal configurado | “El evento «Receso» no cabe en la ventana de la posición 2 (08:10–08:20).” |
| V2 | Duración de la hora académica fuera de rango | “La duración de la hora académica debe estar entre 30 y 90 minutos.” |
| V3–V6 | Contrato interno inconsistente | “Error interno de configuración del horario. Vuelve a cargar el preset o guarda la configuración de nuevo.” |
| V7 | Curso sin turno | “El curso 2.º A no tiene turno. Elige Mañana o Tarde en la tabla de cursos.” |
| V7 | Turno inexistente | “El turno «X» del curso 2.º A no existe. Elige un turno registrado.” |
| V8 | Aula fija activa y curso sin aula | “El curso 2.º A no tiene aula fija. Asígnale un aula o pulsa «Completar aulas fijas».” |
| V9 | Estudiantes no válidos | “El curso 2.º A tiene un número de estudiantes no válido. Indica un número mayor que 0.” |
| V10 | Curso sin plan | “El curso 2.º A no tiene plan de estudio. Asígnale uno en la tabla de cursos.” |
| V10 | Plan sin materias para el año | “El curso 2.º A usa el plan «31059», pero ese plan no tiene materias para 2.º año.” |
| V10 | Docente sin materias | “El docente «X» no tiene materias asignadas. Asígnale al menos una.” |
| V11 | Curso con plan no válido | “El curso 2.º A tiene un plan de estudio no válido: «X».” |
| V12 | Disponibilidad fuera de la rejilla | “La disponibilidad del docente «X» tiene un día o una franja fuera de la rejilla configurada.” |
| V13 | Sin docente asignado a la materia | “El curso 1.º C (Tarde, plan 31060) necesita la materia «Biología, ambiente y tecnología», pero ningún docente la tiene asignada en ese plan.” |
| V13 | Solo docentes de otro turno | “El curso 2.º A (Tarde, plan 31059) necesita «Ciencias naturales». Solo la tiene Carlos Lucena, que trabaja en Mañana y no tiene disponibilidad en Tarde.” |
| V13 | Sin disponibilidad en el turno | “Los docentes A y B tienen «Ciencias naturales», pero ninguno tiene disponibilidad en las franjas del turno Tarde.” |
| V13 | Docentes de otro plan o año | “Los docentes A y B la tienen, pero en otro plan / pero no para 2.º año.” |
| V14 | Demasiados bloques para el turno | “El curso 1.º C necesita 42 bloques semanales y su turno Tarde solo tiene 40 franjas.” |
| V15 | Aulas móviles sin aulas | “El modo de aulas móviles está activo, pero no hay aulas registradas.” |
| V16 | Aula o materia sin tipo | “El aula «A1» no tiene tipo de aula.” / “La materia «Matemática» no tiene tipo de aula requerido.” |
| V17 | Tipo requerido sin aulas | “La materia «Educación Física» del curso 1.º C requiere un aula de tipo «Cancha», pero no hay ninguna registrada.” |
| V18 | Aula fija de tipo incorrecto | “El aula fija del curso 1.º C es «L1», de tipo «Laboratorio», pero debe ser del tipo general «Aula de estudio».” |
| V19 | Preferencia fuera de la rejilla | “La preferencia 1 del docente «Ana» tiene el día 5, fuera de la semana configurada.” |
| V20 | Docente único candidato con más carga que franjas | “«ELIS MESONES» (Tarde) es el único que puede dar Física y Química en el plan 31060: suma 52 bloques y solo tiene 40 franjas disponibles.” |
| V21 | Capacidad del turno insuficiente | “El turno «Tarde» necesita 474 bloques semanales y los docentes disponibles solo ofrecen 450 franjas en ese turno.” |
| V22 | Aula fija compartida por varios cursos del mismo turno | “El aula «Aula 11» (Tarde) es la referencia de 1.º C y 2.º A: juntos necesitan 70 bloques de «Aula de estudio» y solo hay 40 franjas.” |

## Diagnóstico de V13

V13 comprueba, en este orden:

1. ¿Algún docente opta por la materia en el plan del curso (titular o suplente)?
2. ¿Su plan declarado coincide con el del curso?
3. ¿El año del curso está entre sus años declarados?
4. ¿Tiene disponibilidad que se solape con las franjas del turno del curso?
5. Si el docente declara turno, ¿coincide con el turno del curso?

El mensaje debe nombrar la materia y el plan, y distinguir:

- **Sin asignación**: ningún docente la tiene en ese plan.
- **Otro plan**: la tienen, pero en otro plan.
- **Otro año**: la tienen, pero no para ese año.
- **Otro turno**: la tienen, pero su turno no coincide.
- **Sin disponibilidad**: coinciden turno/plan/año, pero no hay franjas disponibles.

Nunca debe mostrarse el índice interno `materia_idx`; se traduce a
`SolverConfig::materias[idx].nombre`.

## Diagnóstico de V20 (carga forzada por docente)

V20 suma, para cada docente, los bloques de las materias-curso en las que es el **único
candidato elegible** y los compara con las franjas reales en las que puede dar clase
(unión de `slotsDisponibles` de esos cursos, respetando turno y disponibilidad).

- Es una condición **necesaria**: un docente solo puede dar una clase por franja.
- La unión incluye **todos** los rangos declarados para un mismo día (por ejemplo, antes y
  después del receso), no solo el primero.
- No compara contra `horas_aula`: el exceso de horas es blando y no convierte el modelo
  en infactible.
- Informa **todos** los docentes afectados en un mismo mensaje, no solo el primero.
- La acción propuesta es repartir esas materias con otro docente del mismo turno o
  cambiar el turno de algún curso.

V21 es una comprobación de capacidad más gruesa: la demanda total de bloques de los
cursos de un turno no puede superar la suma de franjas en que los docentes pueden dar
clase en ese turno. Solo puede dar falsos negativos, nunca rechazar una configuración
viable.

## Diagnóstico de V22 (aulas fijas compartidas)

V22 solo se aplica con `aula_fija = true`. Agrupa los cursos por **(turno, aula de
referencia)** y suma los bloques de las materias cuyo tipo coincide con el del aula de
referencia; las clases de otros tipos se desplazan y no consumen esa aula. Si la suma
supera las franjas del turno, la configuración es infactible.

- Es una condición **necesaria**: detecta la sobrecarga de una referencia, no todos los
  bloqueos por clases desplazadas.
- Informa de **todos** los grupos afectados en un mismo mensaje.
- La acción propuesta es asignar aulas fijas distintas o desactivar el uso de aulas fijas.

## Mensajes de resultado no factible

Cuando CP-SAT responde `INFEASIBLE`, `ServicioGeneracion` muestra el diagnóstico del
solver en lugar de un texto genérico:

- Las causas se redactan con entidad real, condición y acción (`analizarFallo`).
- El prefijo técnico `Causa (N)` y las líneas `Entorno:` y `Wall time:` no se muestran;
  se filtran en `formatearNoFactible` y el texto completo queda en `qWarning`.
- Si el solver no aporta detalle, se conserva el mensaje genérico
  «No existe una solución factible para los datos y la configuración actuales.».
- El caso «no atribuible» explica qué se comprobó y qué revisar, sin códigos internos.

## Mantenimiento

Al cambiar un mensaje:

- Actualizar las pruebas de `test_validador_entrada`, `test_cargador_configuracion`,
  `test_contrato_solver` y `test_servicio_generacion`.
- Comprobar que el texto visible no contiene `V1:`…`V22:` ni `Causa (` ni `Entorno:`.
- Mantener el detalle técnico en `qWarning` para soporte.
