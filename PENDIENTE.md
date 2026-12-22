# Pendiente para la próxima sesión

Notas de trabajo (no son instrucciones de instalación).

## Mario pingüino: sigue con fallos (captura de Diego, 22-12-2026, 19:46)

Captura en el juego, estilo NSMB Wii, pradera, Mario pingüino de pie:

- **Falta la barriga blanca:** el cuerpo sale todo azul oscuro. En el Wii el traje lleva el pecho y la barriga blancos.
- **La cara se ve deformada:** la nariz y el bigote salen estirados hacia delante. Puede que algunos vértices sigan sin la
  matriz de unión (bind) correcta, o que la textura de la cara esté mal asignada.
- **Brazos y manos fuera de sitio:** se ve un guante blanco suelto delante del pecho.
- **Los pantalones rojos salen demasiado anchos/bajos.** Revisar la escala del cuerpo y de las caderas.
- La capucha (cabeza azul) sí está bien.

Por dónde empezar:

- `tools/penguin_model.py`: cada pieza del Wii (cuerpo, barriga, cara, manos) va a un hueso de SMM2. Comprobar qué
  FSHP recibe la barriga (puede que se vacíe o que use la textura del cuerpo), los índices de huesos de las manos y
  las matrices inversas de unión.
- Renderizar el modelo resultante en reposo y con la animación de estar quieto, y comparar con el Wii antes de
  desplegar.

## Otros pendientes

- Fondos: probar subterráneo, castillo, nieve y casa encantada (modo de un solo material, `tools/dv_flat.py`). El
  desierto todavía se ve con neblina. Faltan agua, bosque, cielo y barco volador.
- Pingüino: que el objeto se quede quieto en el suelo, la pose de deslizarse, bolas de hielo y agarre en el hielo.
- Mecánicas Wii: tierra que sube, plataformas que giran, champiñones que bailan, géiseres de arena, arena movediza y
  zonas ocultas.
- Música: comprobarla de oído (en el registro se escribe bien).
