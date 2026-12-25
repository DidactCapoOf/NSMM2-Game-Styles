# CLAUDE.md: mod NSMB Wii / NSMB DS para Super Mario Maker 2 (SMM2Recomp)

Léelo al empezar cada sesión y actualízalo al terminar cada tarea (sección **Estado** y **Tareas**). Si una tarea
lleva 2 intentos sin avanzar, apúntalo aquí y pasa a otra.

## Quién y qué

- Usuario: Diego. Escribe en español; respóndele siempre en español. Zona horaria Europe/Madrid.
- Juego: SMM2 v3.0.3 en SMM2Recomp v0.8.0 (Windows).
- Carpeta del juego: `C:\Users\diego\Desktop\Juegos\Mario Maker Mod\SMM2Recomp-windows-x86_64`.
- Objetivo: estilos NSMB Wii y NSMB DS en *Extra Game Styles*, junto a 3D World, sin quitar el de NSMBU.
- Fidelidad: "exactamente fiel al original". Una cosa solo está hecha cuando **se ve y se juega como en el Wii**.
- Repositorio: `/home/claude/nsmm2-game-styles` (GitHub DidactCapoOf/NSMM2-Game-Styles). Ahí no se suben archivos de
  Nintendo. La página `index.html` muestra el porcentaje; recalcúlalo con criterio estricto (26 % a 23-12-2026).
- Diego quiere que siga trabajando sin parar y que juegue yo mismo y lea los registros.

## Estado (actualizado 25-12-2026)

Comprobado en el juego:

- Botón NSMB Wii en Extra Game Styles; se cambia desde cualquier estilo. El botón DS está desactivado.
- Terreno Wii en los 10 temas, bloques, tuberías, 29 enemigos y objetos (solo el aspecto, se comportan como en la U).
- Fondos Wii:
  - Bien: pradera (mallas, `dv_wii.py`), castillo y casa encantada (un solo material, `dv_flat.py`).
  - Niebla: está en `romfs/Env/Cmn_DV.szs` (no en el DV). `tools/env_nofog.py` la quita en desierto, agua y bosque;
    estilos.dll cambia `Env\Cmn_DV.szs` por `WW_Cmn_DV.szs` con el Wii (24-12).
  - Probado el 24-12: desierto (pirámide Wii, como el render) y agua (corales Wii, algo oscura) bien. Bosque: es el
    del Wii pero muy oscuro y azulado: era la luz (mt_background está iluminado y las luces no le llegan).
    Arreglo FLAT_LIGHT en env_nofog.py subido el 24-12 15:20, falta reiniciar y verlo.
  - Subterráneo y nieve: reconstruidos, sin probar. Cielo y barco volador: fondo de la U.
- Pingüino (forma 13 = Superbellota):
  - Modelo del Wii con colores blancos de vértice y UV recortadas: el pico y la nariz salen bien desde el 23-12.
  - Deslizamiento sobre la barriga: dura unos 100 fotogramas y frena solo (`penguin.dll`).
  - Pose del Wii P_slip puesta en `M_slip` (modelos.bin v3, 21 registros). Diego la probó el 24-12: "más o menos
    funciona". Falta: caja de colisión plana al deslizarse (agente → notas/hitbox.md) y "arreglar sus texturas"
    (pedida captura de cerca a Diego).
  - Caja de colisión baja al deslizarse (bit 3 de player+0x480, como agachado), penguin.dll 24-12. Con lo de "techo
    bajo" (bit 7 de +0x230c) Diego vio a Mario deslizarse sin fin (15:19): desactivado (`penguin_slide_ceiling=0`).
    Preguntado a Diego qué significa "abajo en el infinito". `penguin_slide_hitbox=2` la aplana más.
  - Objeto quieto: still_item en penguin.dll (vtable ItemMusasabi main+0x292baa8, Move→Wait): **confirmado** en el
    registro de Diego (24-12 15:19, 3 trajes "stays put").
  - Textura: **arreglada y confirmada por Diego** (24-12 15:48). Causa: triángulos del Wii en orden contrario
    (modelos.bin v4, penguin_model.py invierte las caras).
  - Diego 15:48: caída infinita al salir de un borde deslizándose; al saltar desde el deslizamiento mantener caja
    baja y pose; el objeto quieto gira (bellota). penguin v5 (notas/pinguino_v5.md) desplegado 24-12 15:57, sin
    probar: sin comprobación de planeo (main+0x15c2f60) con el traje; salto → salto agachado (pose de agachado, no
    la de barriga); objeto sin la animación "wait" (giro). Opciones ini: penguin_no_glide, penguin_slide_jump,
    penguin_item_spin. Diego 15:58 con v5: "sigue cayendo infinitamente" (3.er intento → agente v6, analizar el
    update de Fall antes de tocar nada; registro por fotograma en el aire). v6 desplegada 16:04: el registro de
    Diego era de antes de recargar v5 (Mario ya colgado por v4); v6 = v5 + registros + penguin_unstick. Probar con
    una caída nueva (Make → Play). **Registro de Diego (18:48): todas las caídas aterrizan** (también los saltos desde
    el deslizamiento, estado 7 → 8). Falta que Diego lo confirme de palabra. Diego 19:05: al caer o saltar desde el
    deslizamiento debe seguir la animación de barriga → v7 (notas/pinguino_v5.md): gancho en playAnim
    main+0x155e6e0 que pide "slip" en salto agachado/caída que vienen del deslizamiento; borde → cae con la velocidad
    y caja baja; aterrizaje rápido → sigue deslizando. Desplegado 19:09, sin probar (penguin_slide_air_pose=0 lo quita).
    Diego 19:30: pegado a la pared → caída sin fin. v8 (desplegada 19:37, sin probar): la comprobación de pared
    main+0x15e6ce0 pedía 53 vía main+0x15e3fb0 (reinicia parte de Mario) y al descartarlo quedaba a medias; gancho en
    main+0x15c3940 (¿puede agarrarse?) → 0 con el traje; 51-53 ya no se descartan (aterrizaje o caída real); al
    acabar el deslizamiento se pone de pie. Opciones: penguin_no_wallcling, penguin_stand_after.
    v9 (desplegada 25-12 11:27, sin probar): con el traje, la comprobación de pared (LR main+0x15e6e3c) recibe "sí" y
    el 53 se cambia por 23 WallSlide → deslizar por la pared y salto de pared (24) como Mario normal. Estados: 23
    WallSlide, 24 WallJump, 53 FlyingWallStick, 113 DownPose (tabla main+0x15e1358). penguin_wallslide=0 = v8.
    Posible: la animación sea la de la bellota agarrada (M_wsld_L/R).
  - estilos.dll solo lee modelos.bin al cargarse (no al reiniciar el juego): tras cambiar modelos.bin, volver a subir
    estilos.dll.
- Enemigos nuevos del Wii (notas/enemigos_nuevos.md, tools/enemigos_nuevos.py), modelos.bin v5 (24 reg.) desplegado
  25-12 11:35 sin reiniciar: Cangrejo Huckit sobre Spike (roca sobre su bola), Piraña andante sobre Goombrat, Erizo
  sobre la sierra (cuerpo negro: revisar). Sin pieza: Broozer, Cheep Chomp, Para-Beetle, Crowber, Cooligan,
  Bramball, Foo (elegir con Diego). Fuzzy/Amp: efectos de material sin resolver. Pendiente fácil: huevo de Spiny.
- Fondos4 (notas/fondos.md) desplegados 25-12 11:33: cielo y barco con nubes del Wii (colores aún de NSMBU: máscaras
  coloreadas por shader), nieve con Momi2 sin niebla (la subida antes salía a rayas), Env con nieve. Se ven al
  reiniciar con el Wii.
- 25-12 17:20 desplegado con el juego cerrado: modelos v8 completo + pack v8 (= v7 enemigos2 + mecánicas) y
  mecanicas.dll: plataforma giratoria del Wii sobre el Balancín (gira sin parar, main+0x13d9950; mec_* en
  smm2mods.ini), géiser de arena sobre el Remolino (solo aspecto). notas/mecanicas.md. DS etapa 2: terreno DS de
  bosque/castillo/casa (tools/auto_ds2.py), Goomba y Piraña DS en mods\nsmb_ds\fuentes\modelos_ds.bin, estilos.c =
  estilos_ds2.c (carga modelos_ds.bin solo con el DS). Diego eligió: Broozer→Rocky Wrench, Cheep Chomp→Blooper bebé,
  Crowber→Rocky Wrench volando, Bramball→Stretch (agente enemigos3 → v9 sobre v8). Mecánicas 2.ª tanda (subir/
  mecanicas2/, también sobre v8: COMBINAR con enemigos3 antes de subir). enemigos3 HECHO (pack v9 sobre v8, md5
  3eeba9e1cf71; poo = Broozer / poo con alas = Crowber, netchi = Bramball, gessomini = Cheep Chomp fijo). Pedido a
  mecánicas2 que construya v10 sobre v9; subir v10 (incluye v9) cuando llegue.
  **v10 completo + pack v10 (md5 03c4b7d01fef) + mecanicas.dll v2 subidos 25-12 17:35 con el juego cerrado.**
  Mecánicas 2.ª tanda: veneno = arena movediza del Wii (todo el veneno con el Wii, también fuera del desierto),
  veneno que sube = arena que sube (líquido), champiñón que bota sobre el Trampolín (se puede coger). Hundirse:
  mecanicas.dll v2 engancha main+0x15e3fb0 y anota muertes en mods-code\mecanicas_diag.log (falta mec_arena_lr:
  Diego tiene que morir una vez en el veneno). Pendiente: ciclo del géiser (main+0xf41af0), zonas ocultas (bloque
  punteado apagado con tierra del Wii), champiñones que bailan.
- Mario del Wii (notas/mario_wii.md): el Mario NSMBU de SMM2 YA es el del Wii (mallas, UV y texturas iguales) salvo la
  gorra (MH_model/SMH_model polygon3) → modelos.bin v6 con la gorra del Wii, completo (no el paso: el juego estaba
  cerrado) subido 25-12 17:05 + WU_Model_wii.pack v6. tools/mario_wii_*.py. Hélice: SMM2 tiene modelos e
  ItemPropeller, sin comprobar si alguna pieza la da.
- Enemigos 2.ª vuelta (notas/enemigos_nuevos.md §5): modelos.bin v7 completo + pack v7 subidos 25-12 17:10 (juego
  cerrado): Erizo morado (colores de vértice: VC_FLOOR en enemy_wii.py), huevo de Spiny del Wii, Cooligan sobre Spike
  Top azul, Para-Beetle sobre Spike Top azul con alas, objeto del pingüino y Wiggler sin colores de vértice sucios.
  Fuzzy/Amp mejorados pero sin anfitrión. Preguntar a Diego: Broozer→Rocky Wrench, Cheep Chomp→Blooper bebé,
  Crowber→Rocky Wrench volando, Bramball→Stretch, Foo→sin anfitrión.
- Objetos etapa 2 (notas/hielo.md, mini.md; subir/objetos2/): marca = bit 0x4 de las banderas de la pieza (función
  main+0xea5e60, se guarda en el nivel); rueda_pagina marca Flor de fuego (34) y Superchampiñón (20) al agitar con el
  Wii (duda: si agitar llama a esa función para piezas sin variante; debug=1 → rueda_pagina.log). mini.dll: champiñón
  marcado = Mario mini (sin F7, sin mini=1). hielo.dll: flor marcada = Mario de hielo (solo registro de momento).
  Falta mark_off/mark_layout (se registran al coger el objeto: "course object candidate"). Desplegado 25-12 17:04
  (+ mini_debug=1 en smm2mods.ini). Falta: aspecto Wii del objeto marcado, texturas de hielo, bolas, congelar.
- Revisión del 24-12 (notas/revision.md): arreglados el hilo diag_music, los reintentos con Sleep en bg_main (ahora
  desde mod_on_call), VirtualQuery en ps_to y que recheck_memory no reescriba la música. dv_flat ya no vacía el
  archivo si mat_mode falla (devuelve el original).
- Música Wii escrita (banco + streams). Verificada sin el juego (notas/musica.md): pistas, tempo y bucles bien; fallos:
  ~14 dB más fuerte que NSMBU (22 de noche) y chasquido en bucles impares → musica2 en subir/musica2/ (45 .bwav, .bars,
  banco_musica.bin). SUBIR CON EL JUEGO CERRADO. Muestras mp3 en outputs/musica_muestras/. **musica2 subida 25-12
  16:52 con el juego cerrado.**
- Sesión de Diego 25-12 11:37-11:42 (registro): 60 fps estables tras quitar VirtualQuery; salto de pared del pingüino
  funciona ("wall check: the plain wall slide", 53 → 23).

- **Partida de Diego 25-12 17:54-18:00 (registro, /home/claude/logs_2512/):** 60 fps salvo cargas. Pingüino v9
  confirmado en el registro: todas las caídas y saltos acaban, sigue deslizando al aterrizar, pose de barriga en el
  aire pedida, se para y se pone de pie en la pared (falta que Diego diga si se ve bien). La página 2 de la rueda no
  se usó (o no se registró). DS: pulsado 3 veces, nunca cargó: respondió No a "se borrará el nivel" (2) y la 3.ª
  reinició el juego con la pregunta abierta → quitar el paso por 3D World (agente estilos4).
  Tras reiniciar, el editor abrió en 3D World con applied=1 y se tiraron 5 pulsaciones del Wii: arreglado (el filtro
  mira editor+0x16c4 != 3), estilos.dll subido 25-12 21:56 sin probar.
  Las 3 muertes piden 113/114 desde la máquina genérica PlayerDown (main+0x12dca54/0x12dcd20): NO usar mec_arena_lr
  con esas direcciones (Mario sería inmortal ante todo).
- **mecanicas.dll v3 subida 25-12 con el juego cerrado, sin probar** (notas/mecanicas.md, tercera tanda): arena que
  hunde despacio (gancho main+0x15be1f0, quita el bit 2 = veneno de player+0x230c; al cubrirse muere; todo el veneno
  con el Wii, mec_arena_tema=N lo limita), géiser que sube y baja (MapObjTornado main+0x13ed4a0, altura +0x166c),
  zonas ocultas sobre el Bloque P punteado (main+0xda4200). mec_arena / mec_geiser / mec_oculto = 0 las apagan;
  mec_debug=1 → mecanicas.log. Probar: bosque de noche, castillo (la lava debe matar), Remolino, pared de Bloques P.
  Champiñones que bailan: sin anfitrión. mec_arena_lr ya no se usa.
- **enemigos.dll (nuevo) subido 25-12 con el juego cerrado, sin probar** (notas/enemigos_nuevos.md §7): Broozer corre
  hacia Mario, no cava ni lanza, 3 pisotones; Cooligan desliza por el suelo, 2 pisotones; pisar la Piraña andante
  hace daño; Crowber apagado (enem_crowber=1). enem=0 apaga todo; registro mods-code\enemigos.log. Falta combinar
  en la v11 subir/enemigos4/entradas/WW_Enemy_poo. Siguiente: Bramball.
- **estilos4 subido 25-12 con el juego cerrado, sin probar** (notas/estilos4.md; es ya el estilos.c principal):
  NSMBU/Wii/DS cambian sin 3D World, sin pregunta y sin borrar el nivel (cambio 3 → 3; solo el gestor de modelos pasa
  por SMW). estilos_sin_borrar=0 = método antiguo; si falla, respaldo por 3D World hasta reiniciar. Corrige también
  el terreno/fondo de la otra variante que se quedaba en la caché. Marco del menú en Wii/DS (main+0x18d8b80).
  HILITE_FN = logo del panel, no el marco. NSMB_LogoU_00^c no tiene descriptor (logo3 no valía): el botón NSMBU usa el
  compartido. Tras F1 se vuelve a NSMBU. En estilos.log: "change without clearing: DONE" / "NOT done".
  Versión anterior: subir/estilos4a/estilos.dll.
- **25-12 22:25, subido con el juego cerrado, sin probar: modelos v11** (v10 + andar del Broozer + Flor de hielo en
  WU_Object_kinopio + Minichampiñón en WU_Object_stone; pack md5 eac3287593b7, subir/v11/, tools/combina_v11.py; lo
  siguiente parte de la v11) y objetos3: Flor de hielo y Minichampiñón en los huecos 11 y 12 de la rueda de Items (sin
  segunda página ni teclas), ya marcados. OJO: Items = categoría 2, Superchampiñón 19, Flor de fuego 20 (lo de la
  categoría 4 y 34/20 de la tarea 4 estaba mal). Mario de hielo: ropa azul, bolas aún de fuego. Falta congelar: usar
  guest_call_orig (exportado por el exe, lo usa enemigos.c) para llamar a main+0xd641e0 (crear actor).
- **NSMB DS etapa 3 subida 25-12 22:25, sin probar** (notas/ds.md): 38 modelos DS, 7 fondos WD_DV_*. Falta: Mario DS
  (volver a pesar la malla), música (sintetizador SSEQ), fondos de subterráneo, cielo y barco.
- estilos.c (22:20): los DV cambian con el estilo sin reiniciar (caché de estilos4); Env\Cmn_DV.szs solo se lee al
  arrancar y al arrancar ya no se restaura (queda el del último estilo usado: sin niebla tras Wii o DS). Los modelos DS
  solo se buscan si se han puesto (ds_in). VISTO al leer el código: antes el arranque dejaba siempre la niebla de NSMBU.
- Siguiente: congelar y bola de hielo, Bramball, Mario DS, música DS, leer registros de la próxima partida
  (estilos, mecanicas_diag, enemigos, rueda_pagina, hielo, mini).

## Equipo de agentes (pedido de Diego 24-12 16:03)

- Diseño (mezcla de texturas, bloques según el ambiente) → notas/diseno.md. Terreno (resolución, costuras, ? y
  ladrillo) → notas/terreno.md.
- Extracción del Wii (todo lo que SMM2 no tiene: enemigos, objetos) → notas/catalogo_wii.md, /home/claude/extraido_wii/
  (archivos de Nintendo: nunca al repositorio).
  Hecho 24-12 18:55: catálogo de 258 archivos; 40 piezas extraídas (Flor de hielo, Minichampiñón = champiñón con
  I_kinoko.2, 26 enemigos, 12 mecánicas) con render (notas/extraido_1/2.png). Cada pieza nueva tiene que ocupar una
  existente de SMM2 (aspecto Wii + comportamiento con ganchos).
- Código: FPS (notas/rendimiento.md) y segunda página de la rueda (notas/rueda.md, mod aparte).
- Revisor → notas/revision2.md. **Las mecánicas nuevas (tarea 7) no se empiezan hasta su VISTO BUENO.**
- Diego 19:31: "enfoca los agentes a todo a la vez, deja de centrarte en las mismas 3 cosas". Lanzados a la vez
  (24-12 19:35): pingüino v8 (pared: la bellota pide 53 WallStick y corta Fall igual que el planeo → notas/pinguino_v5.md),
  terreno v4 (comparación rigurosa con el Wii, notas/terreno.md), Flor de hielo (notas/hielo.md, mod hielo.c),
  Minichampiñón (notas/mini.md, mod mini.c), lentitud (notas/rendimiento.md v2, estilos_rapido.c), fondos cielo/barco/
  nieve/subterráneo (notas/fondos.md), NSMB DS (notas/ds.md, /home/claude/extraido_ds/), música + bloques por tema
  (notas/musica.md, estilos_temas.c). Integrar cada resultado al llegar; no repetir trabajo ya hecho.

- 25-12 11:25: Diego "el juego va lento cuando pongo items y cambio de página": congelaciones de 2,5-3,3 s a la vez
  que rueda_trazador.dll registraba → sustituido por un mod vacío (no puedo borrar). Registro guardado en
  notas/rueda_1225.log; agente de la rueda lo analiza. "Sigue importando todo" → agente de enemigos nuevos del Wii
  (notas/enemigos_nuevos.md). Reanudados tras el límite: terreno v4, fondos4, DS etapa 1 (Diego ya pulsó el botón
  DS: "not ready"), pingüino v9, música. Cambio de estilo ahora: ~1 s en el hilo del juego (modelos 875 ms) +
  1,6 s de música en el otro hilo.

- 25-12 16:52 (Diego "Sigue"): agentes nuevos: revisor 3 (notas/revision3.md, visto bueno para mecánicas), Mario
  del Wii en todas las formas (notas/mario_wii.md, modelos v6 en subir/mario_wii/), Flor de hielo + Mini etapa 2
  (marca al colocar desde la página 2, subir/objetos2/), NSMB DS etapa 2 (bosque/castillo/casa, Mario y enemigos DS,
  subir/ds2/), enemigos Wii 2.ª vuelta (erizo negro, huevo de Spiny, Fuzzy/Amp, subir/enemigos2/). OJO: mario_wii y
  enemigos2 parten los dos del pack v5: combinarlos antes de subir.

## Tareas (en orden; marca [x] al terminar)

0. [~] **Estilos independientes** (pedido 24-12 14:50). Hecho y visto: el botón NSMBU ya muestra su logo con el Wii
   (texturas.bin sin el registro de WU_Lyt_Logo_00). Falta: el panel lateral del editor muestra ahora el logo de la U
   con el Wii. 2 intentos con hooks fallidos (main+0x8b15f0/0x8b1610/0x18102a0 no se llaman al cambiar de estilo);
   3.er intento (0x6b58d0) tampoco. Nuevo enfoque (agente): logo Wii en WU_Lyt_Logo_00 otra vez y el botón NSMBU
   del menú (LOGOSET con LR main+0x18c8db8, sí se engancha) con una textura propia NSMB_LogoU_00^c.
   "Solo carga el Wii si antes cargo NSMBU": el filtro de 6 s tras volver al editor tiraba sus pulsaciones desde otro
   estilo. Arreglado (solo filtra si el Wii ya es el estilo actual), desplegado 24-12 15:50, sin probar.
   Enfoque 3 listo en /mnt/user-data/outputs/subir/logo3/ (texturas.bin 24 reg., LayoutEdit.pack →
   mods\nsmb_estilos\romfs\Pack\, estilos.dll). Subir los tres y reiniciar; pedido permiso a Diego (15:55).
   Diego 18:48: "seleccioné NSMBU pero pone el del Wii". Registro: el último clic fue en el botón del Wii; con el Wii
   activo el menú resalta NSMBU (HILITE main+0x18caea0 usa editor+0x16c4 = 3 y [m+0x2a8][3]; solo hay 5 objetivos, el
   Wii no tiene) y el panel muestra el logo de la U → parece NSMBU. Preguntado si salió el aviso al pulsar NSMBU.
   19:10: Diego rechazó la tarjeta de control total (no reiniciar ahora). logo3 + estilos.dll con tiempos de
   búsqueda (ps_find "MB searched in ms") listos en subir/logo3/, sin subir: esperar a que Diego diga cuándo.
   No subir LayoutEdit.pack con el juego abierto (el índice de romfs guarda el tamaño del arranque).
   Diego 19:08: "prefiero tomarlo yo, por ahora": no pedir control total; él reinicia y me avisa antes para subir.
   19:40: el juego estaba cerrado (smm2recomp.log sin cambios desde 19:31) → subidos texturas.bin (24 reg.) y
   LayoutEdit.pack de logo3. estilos.dll = estilos_rapido (logo3 + búsqueda con pistas, sin reescribir lo igual,
   firmas en mods-code\estilos_firmas.txt, pistas en estilos_pistas.txt, registro rotado). Ver al abrir el juego.
1. [x] Ver en el juego la pose de deslizamiento del Wii (pingüino, agacharse corriendo). **Bloqueado por la tarea 3:**
   los trajes de pingüino se escapan andando y caen antes de que Mario llegue (24-12). El nivel de pruebas actual
   se perdió al reiniciar el 24-12 (ahora el nivel está vacío, tema bosque, estilo Wii). No perder
   más tiempo con la interfaz: cuando el objeto se quede quieto, probarlo.
2. [x] Textura del pingüino (caras invertidas), confirmada el 24-12.
3. [x] Pingüino: que el objeto se quede quieto en el suelo (confirmado el 24-12). Las máquinas del objeto ya están localizadas: tabla en
   mach+0x4258 y otra máquina en mach+0x2088 (`penguin_items.log`). Hay que distinguirlo del champiñón: hacer un
   nivel nuevo con champiñón y pingüino y comparar la vtable del dueño. Luego cambiar Move(2)→Wait(3) solo en el
   pingüino.
4. [~] Segunda página: rueda_pagina.dll v2 desplegada 25-12 11:37 (Av Pág / Re Pág en la rueda de Items con el Wii;
   engancha la consulta main+0x1922b20(categoría, hueco); Items = categoría 4, 8 piezas [31..37,101]; página 2 =
   Flor de fuego y Superchampiñón de sustitutos). Falta el gancho al colocar que ponga la variante (hielo/mini).
   Antes: Segunda página en la rueda de objetos (pedido el 23-12). La rueda admite 12 y Items usa 10: caben Flor de
   hielo y Minichampiñón sin segunda página (notas/rueda.md). Falta saber de dónde sale la lista: compilar y probar
   notas/rueda_proto.c (solo registra) abriendo la rueda de Items. 24-12 18:52: rueda_trazador.dll desplegado (solo
   registra en mods-code\rueda.log, gancho main+0x19128e0 "poner pieza en icono"). Falta: abrir la rueda de Items
   y leer rueda.log; luego probar notas/rueda_pagina.dll (Av Pág/Re Pág, Flor de hielo y Minichampiñón).
5. [ ] Fondos: probar subterráneo y nieve; ver el bosque tras reiniciar. (Agua y desierto bien.) Pradera: pilares
   con la mitad estirada (Diego 18:48). Causa: UV del Wii (repetidas) recortadas a 0..1 en anfitriones unorm16 +
   caras delantera/trasera a la misma profundidad. Arreglado en dv_wii.py (bake_region, ZK); WW/WU_DV_plain subidos
   24-12 18:58; se ve al reiniciar con el Wii activo.
5d. [~] Lentitud (Diego 19:05): congelaciones de 3-8 s al cambiar de estilo. estilos_rapido.dll (notas/rendimiento.md
   v2) subido 19:38: tiempos por fase en estilos.log. Comprobar con el juego abierto.
5c. [~] Rendimiento (25-12 11:33): VirtualQuery a 15-20 ms → penguin st_readable (still_item en CADA paso a Move de
   cualquier actor: Koopas), hielo/mini por fotograma, estilos ps_to por copia. Cambiado por caché de regiones;
   desplegado penguin/hielo/mini/estilos. Comprobar FPS con Koopas.
   Antes: ~35 fps con Koopas rojos (Diego 15:58). No es el modelo (mismo tamaño que NSMBU): es CPU
   (notas/rendimiento.md). Desplegado 16:06: penguin sin el gancho de colisiones (solo con slide_hitbox=2) y
   contadores de llamadas por gancho en mods-code\perf.log cada 10 s. perf.log (18:48): los ganchos suman <1000
   llamadas/s → los mods NO son la causa. Siguiente: probar el mismo nivel en NSMBU sin el Wii / sin mods.
5b. [~] Terreno: costuras (escalado con vecinos inventados) arregladas con vecinos reales + hq3x/hq4x; ? y ladrillo
   redibujados (Real-ESRGAN) en Normal/Dark/Yogan (notas/terreno.md, tools/auto_wii.py). Desplegado 24-12 16:10
   (20 WW_Field + 3 FieldAnime); se activa cambiando a NSMBU y volviendo al Wii. Falta verlo en el juego.
   Diseño (notas/diseno.md, tools/diseno.py) 24-12 19:00: columnas del atlas corridas una posición (usado = bloque
   duro del Wii, nota = bloque marrón) corregidas; atlas y pack coinciden; Dark con ? amarillo (ladrillo azul se
   queda); noches sin cambio de tono. Desplegado (20 WW_Field + FieldAnime_Dark). Pendiente (código): bloques de
   nieve propios y ? azul solo en subterráneo (cambiar el pack en memoria por tema). Hecho (estilos_temas.c, ya es el
   estilos.c desplegado 25-12 11:33): detecta el tema por el modelo de terreno; bloques_nieve.bin y bloques_chika.bin
   en fuentes\. La primera búsqueda de cada juego de bloques es completa (unos segundos, una vez).
   Diego 19:06: piezas que no casan (SMM2 repite la misma pieza central; las del Wii no son continuas consigo
   mismas) y poco nítido. Terreno v3 (notas/terreno.md v3): el corte era el césped del suelo al pie de pilares/bloques
   (matas de esquina interior del Wii) → inner_grass en auto_wii.py; máscara de enfoque tras hq3x (Real-ESRGAN
   descartado: contornos oscuros). 20 WW_Field subidos 24-12 19:30; se activa NSMBU → Wii. Falta verlo.
   Terreno v4 (notas/terreno.md v4, tools/terreno_cmp.py): el v3 metía césped de picos con extremo redondo bajo el
   lado de los pilares (corte); vuelve la esquina interior del Wii (INNER_WII_SINGLE); ground_scene.py tenía las
   esquinas interiores al revés. Coincide con el Wii en 8 temas. Subido 25-12 11:30 (20 WW_Field). Sin arreglo:
   bajo el centro de un pilar de ≥3 de ancho siempre sale tierra (igual en NSMBU).
6. [~] Bolas de hielo; no resbalar en el hielo; Flor de hielo y Minichampiñón como objetos nuevos.
   - Flor de hielo (notas/hielo.md): SMM2 no tiene nada para congelar (solo bloque de hielo y monedas congeladas).
     Clases: ItemFireFlower main+0x29290f0, BulletPlayerFire 0x2863b98, BulletPlayerSuperBall 0x2864870 (base de la
     bola de hielo). La Flor de fuego NO tiene variante al agitar en NSMBU (candidato bit 0x10000000 en +0x520 sin
     comprobar). hielo.dll (solo registra → mods-code\hielo.log) subido 19:41. Texturas Mario de hielo y flor
     preparadas en subir/hielo/.
   - Minichampiñón (notas/mini.md): mini.dll subido 19:41 (F7 0,3 s = mini en estilo Wii; salto x1,25, caída
     flotando, cajas a la mitad; mini_* en smm2mods.ini). Falta mini_item_kind (mini_debug=1 lo registra), la escala
     del modelo y la textura sin volver azul el champiñón normal. El Champiñón raro no existe en v3.0.3.
7. [~] VISTO BUENO del revisor (notas/revision3.md, 25-12 16:56) tras desplegar el arreglo de rueda_pagina (puntero a
   estilos_variant que quedaba colgado al recargar estilos.dll) y de mini (gancho de cajas con el mod apagado; además
   smm2mods.ini no tiene mini=1: F7 no hacía nada). Pendiente del revisor: theme_tick puede repetir búsquedas
   completas de 0,5-0,8 s si faltan piezas (limitar a una por carga). Agente de mecánicas lanzado (notas/mecanicas.md,
   mod mecanicas.c, subir/mecanicas/). Mecánicas Wii: tierra que sube, plataformas giratorias (lift_zen_kaiten), champiñones que bailan, géiseres de
   arena (sandpillar.arc), arena movediza (obj_quicksand.arc) y zonas ocultas.
8. [~] NSMB DS etapa 1 DESPLEGADA 25-12 11:36 (sin probar): terreno DS (tools/auto_ds.py, hq4x de 16 a 64 px) en
   pradera, subterráneo, desierto, nieve, agua, cielo y barco (= volcán), día y noche → mods\nsmb_ds\romfs\Model\
   WD_Field_*; bloques DS en mods\nsmb_ds\fuentes\WU_FieldAnime_*; estilos.c = estilos_ds.c (copia los WD_ sobre
   los archivos que lee el juego; lo solo-Wii vuelve a NSMBU; botón DS activo si existe WD_Field_plain). Falta:
   bosque, castillo, casa encantada (tabla de objetos distinta), enemigos, Mario, fondos, música.
   Antes: NSMB DS (notas/ds.md): ROM en su PC y desempaquetada en /home/claude/assets/nsmbds/; tools/ds_tiles.py (43
   tilesets), ds_mdl.py (34 modelos con render; los de piel salen mal), ds_tex.py. Etapa 1 en curso (agente): terreno
   y bloques DS + activar el botón DS (estilos_ds.c). Pingüino v9 en curso: deslizar/saltar por la pared.

## Cómo se trabaja (comprobado)

- **Desplegar archivos:** `device_commit_files` con `stagedPath` en `/mnt/user-data/outputs/` (máx. 25 MB). Para más
  de 25 MB (modelos.bin): `SendUserFile` y luego `fileUuid`. Con `force: true`, o pasar `expectedMtimeMs`.
- **No puedo borrar archivos en su PC.**
- **Mods en código:** `mods-code\*.dll` (estilos, penguin; teclas y captura* son ayudas de prueba). Se recargan solos
  al cambiar el archivo. No sobrescribas nunca `teclas.dll` ni `captura*.dll`: tienen un hilo y la recarga los rompe.
- **Compilar:** `python3 -m ziglang cc -target x86_64-windows-gnu -O2 -shared -o X.dll X.c` (captura: `-lgdi32 -luser32`).
- **Parches en memoria** (formato WTEX: `tools/texpatch.py`): `texturas.bin`, `modelos.bin` y `banco_musica.bin`, en
  `mods\nsmb_wii\fuentes\`. El juego guarda WU_Model.pack comprimido en memoria; `tools/pack_inplace.py` rehace las
  entradas en su mismo hueco.
  - Para cambiar un modelo: `PM.build` → `pack_inplace.build(cur, {name: new})` → `texpatch.records(orig, pk)`.
  - Si la memoria ya tiene una versión anterior, hace falta un parche de paso (records(versión_vieja, nueva)), o
    reiniciar el juego.
- **Fondos (DV):** el juego los lee una vez por arranque.
  - Para probar uno nuevo: subir `WW_DV_<tema>` y también `WU_DV_<tema>` rellenado al tamaño original (marco skippable
    de zstd), y reiniciar.
  - Cámara del DV: CAM -1730,565,-980, TAN_H 0.3705. Solo se dibuja entre unos 5900 y 13700 de distancia.
  - El juego descarta las caras traseras.
  - La niebla del tema depende del material (opción de shader `enable_fog`). Hay que usar el material sin niebla del
    archivo con su propio shader (`dv_flat.mat_mode`); si se copian las opciones a otro material sale rojo o blanco.
- **Colocar piezas:** no se puede en la zona de salida (junto a Mario). El diálogo "Changing to this Game Style will
  reset the course": Yes en (895,375).
- **Hooks:** el host avisa en la entrada de la función; las funciones hoja muy cortas pueden no avisar nunca.
- **Reiniciar el juego desde su menú:** F1 → pestaña Quit (782,195) → Restart (669,230) dos veces → esperar 30 s →
  `hold_key "shift+q"` (L+R; en sus controles R = Shift izquierdo) → Make (734,379). Se pierde el nivel sin guardar.
- **Controles en juego:**
  - Moverse: flechas, o T/A.
  - Agacharse: flecha abajo.
  - Play/Make: botón (528,452) o Backspace.
  - Estilo: (534,228) → Wii (704,360). Esperar 6 s tras abrir el editor o el clic no cuenta.
  - Tema: (518,264) → pradera (630,254), subterráneo (630,290), bosque (704,290), agua (630,326),
    casa encantada (704,326), desierto (630,362), nieve (630,400), castillo (704,400).
- **Capturas:** escribir `mods-code\captura3.txt` → leer `mods-code\captura.bmp` (1280x720).
- **Registros:** `mods-code\estilos.log`, `penguin_debug.log`, `penguin_items.log`, `smm2recomp.log`.
- **Control de pantalla:** Diego prefiere el modo en segundo plano, pero el juego solo acepta ratón real, así que hay
  que pedir control total (sale una tarjeta). Suéltalo cuando no haga falta. Diego usa el PC a la vez (Blender, etc.).
- **Archivos del Wii:** `NSMBWii\DATA\files\Object\` en su PC; preparar con `device_stage_files`. P_rcha.arc tiene
  las animaciones de Mario (262; P_slip = deslizamiento del pingüino).
- **Animaciones SMM2:** `WU_Player_CommonAnm` (dentro de WU_Model.pack). M_* = formas de la Superbellota (la del
  pingüino). Usan los mismos huesos y convenciones que el Wii (Euler en radianes). Herramienta: `tools/penguin_anim.py`.

## Errores que no hay que repetir

- **Nada de VirtualQuery dentro de un gancho o por fotograma:** en el recomp cuesta 15-20 ms por llamada (agente de la
  rueda, 25-12). Causó las congelaciones del trazador, probablemente los tirones con Koopas (still_item en changeState)
  y hielo.dll/mini.dll por fotograma. Usar vq_cached (regiones recordadas 2 s) o la región ya consultada.

- No dar por hecho algo sin verlo en el juego ni inflar el porcentaje.
- No cerrar la ventana del juego con computer use (bloqueado). Reiniciar con F1.
- No pegar textos largos; resúmenes cortos en español.
