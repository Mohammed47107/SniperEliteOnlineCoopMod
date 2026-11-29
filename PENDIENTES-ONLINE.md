# Coop online: estado y errores conocidos

Lista de trabajo del coop en red (cada jugador en su PC). Se anotan los errores según aparecen en las pruebas y se priorizan después, uno por uno.

Última prueba: **v1.3-exp64** (2026-11-28). Instalada para la próxima prueba: **v1.3-exp67**.

## Funciona

- La partida LAN aparece en la lista, el cliente se une y la misión de campaña carga en ambos.
- **Equipo inicial de campaña** (exp35): rifle según la misión (G43 → SVT desde Missing Contact → Nagant desde Cut Communications) con 5/100, P-38, granadas, botiquines, roca, binoculares. Igual en ambos jugadores.
- La munición se gasta bien y los botiquines curan.
- Al reaparecer, cada jugador recibe otra vez el equipo inicial.
- Reanimar al compañero funciona, y el reanimado puede moverse.
- Los NPC de la campaña aparecen donde deben, incluidos algunos de ambiente que antes faltaban.
- Las cinemáticas se activan a la vez en ambos jugadores.
- Algunas músicas de eventos concretos sí suenan.
- La bomba de tiempo se puede lanzar y explota con su cronómetro.
- El contador de puntos coop funciona.
- **Aparición en los puntos de la campaña** (exp41): al empezar y al reaparecer, los jugadores salen en los puntos de inicio de la misión, juntos. Probado en Karlshorst, Missing Contact y Nordsig HW Plant.
- Los jugadores se mueven bien después de Ready.
- **Sin muros invisibles del coop** (exp64): cada jugador recorre el mapa por su cuenta (Karlshorst, Supply Raid, Reichstag, Meet the Courier, Infiltrarse en la plaza). Los bordes normales del mapa siguen bloqueando.
- **Zonas de "todos los jugadores"**: basta con uno (por ejemplo, el punto de fin de Supply Raid se completó con el jugador 2 en el inicio).
- **Reaparición de objetos del mapa** (exp66): munición, botiquines, etc. vuelven a los 12–27 s; configurable con `ReaparicionObjetos` y `TiempoReaparicion`.
- **Más de 2 jugadores**: con exp51 jugaron 3 y 4 a la vez (varias copias del juego), cada uno en un punto de inicio.
- **Misión fallida** (exp50): se reinicia la misma misión para los dos jugadores, como en la campaña.
- Al reaparecer, un punto con el compañero encima se salta y se usa el siguiente (exp46: radio de 0,5 m en el mismo piso; probado en Karlshorst, level02d y French Cathedral).
- French Cathedral (level03d) ya no pasa a deathmatch y los dos aparecen en el inicio de la misión.
- Nordsig HW Plant se puede completar entera, incluidas las bombas de tiempo para destruir las puertas.
- En Missing Contact los rusos atacan bien a los jugadores y reaccionan a las granadas.

## Errores conocidos (sin prioridad todavía)

### Jugadores
2. **Inmóviles al empezar**: en exp41 ya no pasó (probablemente era la aparición fuera del mapa). Falta confirmarlo en Missing Contact y Meet the Courier.
32. Al volver a unirse tras un cambio de misión, el jugador 2 apareció encima del jugador 1 y quedó trabado un momento; se destrabó solo.
33. **El jugador 2 se desconecta solo** a mitad de misión (level06a, exp50): vuelve al menú sin que nadie lo saque, justo después del aviso `Anim 'unknown' not found`.
34. **Muros invisibles entre zonas**: a mitad de cada mapa (o cada cierta distancia) hay barreras invisibles que solo se pueden cruzar cuando todos los jugadores están juntos (como en el coop local, para no separarse). Hay que quitarlas en online: con varios jugadores corta la fluidez para moverse por el mapa.
*exp53 (34 y 35): las zonas de activación de Snipe (VolumeTrigger, 0x594c40) tienen un tipo en +0x40: 0 = algún jugador dentro, 1 = todos los jugadores vivos dentro. En coop en red, el tipo 1 se trata como tipo 0, y el registro anota cada zona "todos los jugadores" que se activa. Los muros invisibles no son estas zonas (exp53: un jugador solo oye "I think I should wait here" y no pasa). Son triggers de proximidad (ProximityTrigger, 0x593580): con +0x34 = 0 exigen que todos los jugadores vivos estén juntos (cada pareja a menos del radio de +0x2c). exp54 omite esa exigencia en coop en red, pero el muro siguió igual (otro diálogo del tipo "no puedo alejarme de mis compañeros", van rotando) y no se activó ninguna zona: el muro es otro mecanismo o lo abre otra cosa. exp55 anota cada zona de volumen y de proximidad del mapa (tipo, posición) y F10 anota la posición del personaje, para ver qué hay junto al muro.*
*Notas (exp55, Karlshorst): los 8 triggers de proximidad ya cuentan a cualquier jugador; son eventos de misión (cinemáticas del informante y del amigo herido, tanque, katyusha con refuerzos…), no los muros. Hay 60 zonas de volumen y solo 1 de "todos los jugadores", lejos del muro y sin activarse. El muro es otro mecanismo (objeto con colisión de coop o regla del personaje); probablemente es la misma lógica en el coop local. Con exp56 el muro de Karlshorst está en torno a (50, -115); allí solo hay zonas normales y una de tipo 2 (= algún NPC dentro). El diálogo lo reproduce un evento de voz del nivel (Snipe_ServerEntity_Event_AISpeech), o sea que el muro lo arma la lógica del mapa. exp57 anota las condiciones de jugador del nivel (PlayerStatusTrigger; algunas miran el tipo de partida, 0x73619c) por si una de ellas activa los muros solo en coop.*
*El "muro" es una sola línea que cruza todo el mapa (en Karlshorst, z ≈ -116) y lo parte en dos mitades: nadie puede pasar a la mitad donde no hay otro jugador. En PS2 la distancia permitida es mucho más corta (basta doblar una esquina). Probablemente es el sistema de secciones del mapa de consola (memoria): en coop todos deben estar en la misma sección; en PC las secciones son mucho más grandes. exp57: el muro de Karlshorst es el plano z = -112,2 (F10 en x = 46 y x = -50, misma z); no hay condiciones de jugador en el nivel. exp58: la frase no pasa por 0x5b7640 (frases del jugador) ni por eventos de voz con el jugador como hablante. Los NPC enemigos tampoco cruzan el plano: parece un objeto de colisión del mapa (o un límite de sección que afecta a todos), no una regla del jugador. El aviso en pantalla ("I think I should wait here" y similares) es un mensaje de consola, como los de disparo a la cabeza; lo manda una radio del nivel (Snipe_ServerEntity_Radio, 0x591141/0x5911f8), no es lo que frena. exp59 (F8): la Z se queda en -112,21 por la colisión normal contra el mundo: 0x634660 (mover con velocidad) → 0x633c50 (resolver colisiones; junta candidatos con 0x62db60/0x6307d0) → 0x630c60/0x630a90/0x6311f0/0x631ac0 escriben la posición. O sea, el muro es geometría de colisión (por eso frena también a los NPC) que solo existe/está activa en coop cuando los jugadores están en secciones distintas. exp60 (F7): en el muro no hay piezas estáticas candidatas, solo 3 objetos dinámicos (vtabla 0x738458); uno tiene la bandera 0x2000 (banderas 0x6300, id 0x0100008f), que el motor usa como regla especial de choque. exp61 anota también su caja y las consultas de cualquier jugador (para comparar con los bordes normales del mapa). Dato: los bordes normales del mapa solo frenan a los jugadores (en algunos niveles los NPC aparecen detrás y los cruzan), mientras que el muro del coop frena también a los NPC; son objetos distintos. Si la bandera 0x2000 significa "choca solo con quien la tenga", los bordes normales serían los 0x2000 y el muro del coop uno de los otros.*
*exp61 (F7) lo encontró: el muro de Karlshorst es un objeto de colisión dinámico (id 0x0100008f, banderas 0x6300, con 0x2000) con caja x -78,2..180,8, y -11..10,4, z -111,9..-111,7: un plano de 259 m x 21 m x 0,2 m. Los bordes normales del mapa no están en esa lista (son otra cosa). exp62: en coop en red, cada plano así (bandera 0x2000, más de 60 m de largo, menos de 1 m de grosor y más de 3 m de alto) se apaga con la bandera 0x20, con la que el motor desactiva objetos. Resultado: la regla no afectó a ningún otro objeto (los bordes del mapa siguieron bloqueando); el jugador 2 cruzó libremente, pero el anfitrión no, porque la lógica del coop (que corre en el servidor) reactiva el muro en cada frame, antes del choque. exp63: en vez de apagarlo, se quita de la lista de candidatos de choque (0x6308c0, que se sustituye en sus 4 llamadas). En Karlshorst funciona para los dos jugadores (son 2 muros: z = -111,8 y z = -120,3, la "franja"). En Supply Raid hay 2 muros más cortos (37 m norte-sur y 21,5 m este-oeste) que la regla de 60 m no reconocía; la firma común es banderas exactas 0x6300 y 0,2 m de grosor. exp64 usa esa firma (largo de 10 m o más, alto de 2 m o más): probado sin muros en Supply Raid, Reichstag, Meet the Courier e Infiltrarse en la plaza.*
35. **Zonas que exigen a todos los jugadores** (Abandonar la plaza): para terminar hay que esconderse en un agujero donde solo caben 2. Con 4 jugadores vivos es imposible, porque el juego exige que todos los jugadores vivos estén dentro. Funciona si los demás no cuentan: en exp51, tras sacar a un jugador de la partida (1 menos) y matar a otro con F11, los 2 escondidos completaron la misión. Hay que cambiar la condición en online (por ejemplo: basta con 1 o 2 jugadores dentro). Probablemente es el mismo mecanismo que los muros invisibles (34). Ojo: en la campaña y en el coop de consola hay un evento con guion que hace fallar la misión (una granada hace explotar el escondite) si no están todos dentro. La regla nueva tiene que evitar ese evento con los jugadores que no caben (por ejemplo, contar como "todos" solo a los que caben, o a los que están cerca del escondite).
24. **Congelado tras una cinemática**: en Nordsig HW Plant, al acabar la cinemática del tanque de agua pesada, el jugador que la activó queda congelado hasta reaparecer.
25. **Autoapuntado** sin funcionar en online (dejó de funcionar hace varias versiones). El registro muestra que el sistema sí corre para el jugador 1 (modo 1, encuentra candidatos), pero nunca llega a fijar el objetivo.
3. **Aviso de reaparecer** ("Click and hold LMB to join the game"): hay que quitarlo. El clic para reaparecer casi nunca funciona; solo se reaparece por tiempo, y eso está bien.
4. **Inventario entre sub-misiones**: en la campaña se conserva dentro de la misma operación y solo se reinicia al cambiar de operación. En online cada misión empieza con el equipo completo.
5. **Objetos recogidos**: al morir se pierden. Es una preferencia, no un error.
6. **Animaciones de muerte** mezcladas entre las de campaña y el ragdoll del multijugador (NPC y jugadores).
7. **Cámara de bala** desactivada.

### NPC / IA
8. Los NPC **atacan de forma irregular** (exp41). Muchos fijan al jugador con la mirada o la puntería, lo siguen si se aleja, pero solo disparan a veces ("cuando quieren"). Otros no disparan nunca. Un NKVD atacó al jugador 2, recibió un disparo y dejó de atacar. En Karlshorst los rusos casi no atacan; en Missing Contact sí. En el Reichstag los centinelas oyen los pasos y los disparos, pero no ven a los jugadores, así que no disparan. En exp46 (French Cathedral) se ven tres comportamientos con los jugadores: NPC que los ignoran del todo, NPC que los ven pero no disparan, y NPC que sí disparan. En la misión que sigue a Abandonar Nordsig (exp50), los soldados miran al jugador de cerca y no disparan. *Dejarlo para el final: útil para probar.*
9. Los NPC no reaccionan a las granadas lanzadas hacia ellos (los rusos de Missing Contact sí reaccionan).
10. **Faltan NPC** al principio de algunas misiones ("Meet the Courier").
11. Algunos NPC llevan la **skin de jugador online**.
20. Los NPC de bandos enemigos (rusos y alemanes, resistencia alemana y NKVD) a veces se atacan y a veces no, como en la campaña no pasa (Karlshorst, batalla del Reichstag, abandonar la plaza). Parece el mismo criterio irregular con que atacan a los jugadores (8): probablemente es una sola causa.
21. En "infiltrarse en la plaza" los alemanes detectan al jugador, pero no lo atacan.
26. **Los enemigos no sueltan armas** al morir, o las sueltan en otro sitio: aparecen en el minimapa.

### Misión / guion
12. **Acción bloqueada**: no se puede cargar al compañero herido (es esencial en Karlshorst) ni plantar TNT, cargas o trampas de cable. La TNT del nivel actúa como mina de proximidad. También en Disable Katyusha. *Pista: puede ir ligado al error 6 (ragdoll del multijugador). En un jugador, un enemigo que muere por una explosión queda en ragdoll, sin animación de muerte, y tampoco se puede cargar. Pero el compañero herido sí hace su animación de herido, así que en su caso habría otra causa (o además). Código: 0x5e69e0 busca el cuerpo cargable más cercano (lista 0x75a380): salud <= 0, sin la marca de +0x10, tipo de 0x553570 (clase 0x801f → 0xf cadáver; 0x8016 → 0x1c), velocidad (+0x34) <= 0,05, a menos de 2 m y con sitio en el inventario; luego 0x5e4720 añade la acción. exp67: F6 anota cada candidato y el resultado.*
13. **Reloj de misión** parado en 0. Los **tanques** no atacan: en Karlshorst el ruso apareció en otro sitio, pero no hace nada; en el Reichstag uno sigue al jugador con el cañón, pero no dispara.
14. **Objetivos** (exp48: el anfitrión sí carga los objetivos de la misión —6 en Karlshorst, 14 en Nordsig HW Plant—; el jugador 2 carga 0, porque las entidades de objetivo solo existen en el servidor): el texto se queda fijo en "Compass pointer: Objective 1" y la lista de objetivos sale vacía. Los textos de aviso de objetivos solo le salen al host; deben salirle también al jugador 2.
30. **Tab (mapa)** abre el menú del modo online, igual que Escape, en vez del mapa/inteligencia de la campaña. En ese modo Tab sería la tabla de jugadores, que no está implementada.
15. **Música de combate** (al romperse el sigilo y llegar la oleada de enemigos) no suena; solo suena el ambiente. *Causa probable: la función de intensidad de la música (0x4a72c0, Snipe_Music_System) devuelve 0 de entrada si la partida es en red (0x60d650).*
27. **Cada baja suena como "objetivo completado"**, y ese sonido corta del todo la música de ambiente. Rompe la inmersión.

### Flujo de partida
17. "Continuar a la siguiente misión" no hace nada al completarla (confirmado en Nordsig HW Plant). **Causa (exp48):** en un jugador, el servidor local (0x614d80) ve la misión terminada y pide el resumen y la siguiente misión (0x6137d0); en red esa función no se ejecuta. exp50: fallida → reinicia la misma misión en los dos (funciona); cumplida → pasa a la siguiente de la campaña (Nordsig HW Plant → Ayuda a la OSS, funciona en el anfitrión), pero la primera vez el jugador 2 recibió SNIPE_TERMINATED_SERVER_CLIENT_NOT_IN_GAME y tuvo que volver a unirse; en la misma sesión, Ayuda a la OSS → Abandonar Nordsig → la siguiente pasaron sin problemas para los dos (en total, con exp50 falló 2 de 5 cambios de misión, hasta level06b). exp51 usa el avance completo del servidor, igual que el cambio de mapa votado (que el jugador 2 sí sigue). Prueba de exp51 (4 jugadores): Abandonar la plaza → level01b pasó bien para todos los que seguían conectados (se vuelven a unir solos, como con el cambio de mapa). Falta probar más cambios seguidos. Todavía sin la pantalla de resumen. Falta probar. Falta probar.
28. **Fin de misión sin menú** (Supply Raid, level02b): al completarla no sale el menú (cargar, estadísticas, reiniciar, continuar); el juego sigue en el nivel. El registro muestra, justo al final, que falta la animación `human_special_vehicle_rideincar_rest` (el personaje subiendo al vehículo) y un texto localizado. Seguramente el final espera a esa escena con el personaje de multijugador.
29. **Supply Raid (level02b) no se puede completar** (exp47): un objetivo se traba y no se sabe cuál, porque la lista de objetivos sale vacía (14). La misión nunca llega a marcarse como cumplida. Único aviso del juego: `More owners than walk targets` (Snipe_ServerEntity_Event_GroupGoal.cpp), al repartir destinos a un grupo de NPC.
18. Restart no recarga la misión; Change Map a veces se cuelga (0x4af2b0).
19. **Cargar partida** está roto: no lleva al nivel ni al estado guardado.
22. Al fallar la misión y elegir **Reiniciar misión**, se cae el servidor (no el juego).

### Combate
23. El **daño de la pistola** a los NPC está reducido (de cerca hacen falta 3–4 disparos, en la campaña basta 1). Probablemente son las reglas de daño del multijugador.

### Herramientas de prueba
- Registro de **fin de misión** (exp47, con `Log=1`): cada cambio de las banderas fallida / cumplida / salir y del estado de ronda del servidor.
- **F10** (solo con `Log=1`): volcado del jugador local y de su personaje en el registro.
- **F11**: suicidio del jugador de esa ventana (solo coop en red).
- **F6** (solo con `Log=1`): activa/desactiva el registro de qué cuerpos examina la acción de cargar y por qué los descarta.
- **F7** (solo con `Log=1`, en el anfitrión): activa/desactiva la anotación de los objetos de colisión que el motor revisa junto a los jugadores.
- **F8** (solo con `Log=1`, en el anfitrión): activa/desactiva la vigilancia por hardware de la posición (Z) de los jugadores; al desactivar, vuelca en el registro qué código la escribió.

### Notas de las pruebas
- Equipo de los personajes (+0x08): en red los jugadores son del equipo 1; el **3 es el bando NKVD/ruso**. Forzar el 3 (exp39/40) los hizo rusos: los NPC seguían ignorándolos y el autoapuntado dejó de funcionar. Revertido en exp41. El equipo no es lo que impide a la IA atacar.
- Puntos de aparición: el single player usa los de menor prioridad del nivel (en Karlshorst (130.2, -0.2, -196.5)). En red, 0x591700 los rechaza y el juego usa posiciones de respaldo (en Reichstag y Nordsig, fuera del mapa). exp41 los fuerza cuando llevan 5 s sin usarse; exp44 además descarta los ocupados por otro jugador. Posición actual del personaje: actor+4 → tabla de base virtual, entrada +8 = desplazamiento; en esa base +0xc apunta al objeto con la posición en +8/+0xc/+0x10. (+0x70 es un punto fijo.)
- Debajo del mapa: algunas misiones (Reichstag, abandonar la plaza) crean ahí a los NPC de refuerzo y los teletransportan a su sitio. Se nota solo cuando el destino está delante de la mira.

### Ideas para el futuro (no son errores)
- ~~Que los objetos del mapa reaparezcan con el tiempo.~~ exp65: vuelve la reaparición del multijugador (desde exp31 se desactivaba respondiendo "no es en red" en 0x57d0a3/0x57d7d8/0x57dda2). Se puede apagar con `ReaparicionObjetos=0` en `[Online]`. Probado: funciona, y los enemigos sueltan su arma sin duplicarse. exp66: `TiempoReaparicion` (por defecto 50 = la mitad del tiempo del multijugador, 0x512460 llamado desde 0x57cf23); el registro anota el tiempo original de cada tipo. Probado: 12, 18 o 27 s según el objeto (originales 24/36/54 s), iguales con 1 o 2 jugadores.
- Conservar los objetos recogidos al morir.
