# SniperEliteOnlineCoopMod — Sniper Elite (2005, PC Steam): coop online

> **Estado: ALPHA.** Se puede jugar la campaña en coop, pero hay muchos errores conocidos (IA irregular, música, paso a la siguiente misión...). La lista completa y actualizada está en [PENDIENTES-ONLINE.md](PENDIENTES-ONLINE.md).

Mod que permite jugar la **campaña de Sniper Elite en coop por red**, al estilo "Seamless Coop": cada jugador en su PC y a pantalla completa, como en un jugador.

Es la continuación del coop en pantalla dividida de [SniperEliteLocalCoopMod](https://github.com/Mohammed47107/SniperEliteLocalCoopMod). Usa el mismo plugin (`SniperElite.Coop.asi`), que sigue incluyendo el coop local.

No contiene ni distribuye archivos del juego: todo es código propio.

## Qué funciona (alpha)

- La partida LAN aparece en la lista, el segundo jugador se une y la misión de campaña carga en los dos PC.
- Los jugadores aparecen y reaparecen en los puntos de inicio de la misión, como en la campaña.
- Equipo inicial de la campaña según la misión (G43 → SVT → Nagant), con munición, pistola, granadas, botiquines y binoculares.
- Reanimar al compañero.
- NPC, cinemáticas y bombas de tiempo de la misión. Se pueden completar enteras Karlshorst, Supply Raid y Nordsig HW Plant.
- Contador de puntos coop.
- Fin de misión: si se falla, se reinicia la misión para todos; si se cumple, todos pasan a la siguiente misión de la campaña (todavía sin pantalla de resumen).
- Sin muros invisibles del coop: cada jugador puede recorrer el mapa por su cuenta.
- Las zonas que en la campaña exigen a "todos los jugadores" se activan con uno.
- Los objetos del mapa (munición, botiquines...) reaparecen al rato de recogerlos, como en el multijugador.
- Más de 2 jugadores (probado con 3 y 4).
- Objetivos como en la campaña: la brújula apunta al objetivo activo, Tab abre el mapa de Inteligencia (objetivos, descripción y posición de los jugadores) y los objetivos cumplidos se marcan para todos.
- Cargar cadáveres y heridos vivos al hombro y soltarlos (todavía con animaciones raras; el compañero de Karlshorst solo se suelta en la cinemática).

Errores conocidos: [PENDIENTES-ONLINE.md](PENDIENTES-ONLINE.md).

## Requisitos

- Sniper Elite de Steam (`SniperElite.exe` original). El plugin comprueba los bytes antes de tocar nada.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) como `dinput8.dll` en la carpeta del juego.
- Los dos jugadores con la misma versión del plugin.
- Para jugar por Internet: una VPN tipo LAN (Radmin VPN, ZeroTier...). GameSpy cerró en 2014; el plugin redirige `*.gamespy.com` para que la búsqueda de partidas LAN vuelva a funcionar.

## Instalación

1. Instala Ultimate ASI Loader (`dinput8.dll`) en la carpeta del juego, si no lo tienes.
2. Copia `SniperElite.Coop.asi` (de la sección [Releases](../../releases)) a la carpeta `scripts\` del juego.
3. Abre el juego una vez para que se cree `scripts\SniperElite.Coop.ini`.

## Cómo jugar

1. En `SniperElite.Coop.ini` de **los dos** jugadores:
   ```ini
   [Online]
   Activado=1
   Nivel=level01a      ; la misma misión en los dos
   ReaparicionObjetos=1 ; los objetos del mapa reaparecen al rato (0 = como en la campaña)
   TiempoReaparicion=50 ; cuánto tardan, en % del tiempo del multijugador (100 = original)
   ```
   Los códigos van de `level01a` (Karlshorst, la primera misión) a `level08d`. Con `Log=1`, el registro lista todas las misiones en el orden de la campaña.
2. El anfitrión crea una partida **Deathmatch** (LAN, o Internet a través de la VPN). El plugin la convierte en "Coop Networked Game" con la misión elegida.
3. El otro jugador busca la partida en LAN y se une.
4. Los dos pulsan Ready.

Teclas de prueba:
- **F11**: suicidio del jugador de esa ventana, por si se queda trabado. No lo hagan los dos a la vez: si mueren los dos, la misión termina.
- **F10** (solo con `Log=1` en `[Coop]`): vuelca el estado del jugador en `SniperElite.Coop.log`, para diagnosticar.
- **F5** / **F7** / **F8** (solo con `Log=1`, en el anfitrión): herramientas de diagnóstico (comprobaciones de red y mensajes entre entidades, colisiones, posición; ver PENDIENTES-ONLINE.md).

Para reportar un error, activa `Log=1` y adjunta `scripts\SniperElite.Coop.log` (y `SniperElite.Coop.2.log`, `.3.log`... si hay varias copias del juego en el mismo PC).

## Compilar

MinGW de 32 bits:

```
gcc -O2 -shared -s -o SniperElite.Coop.asi Coop\coop.c -static-libgcc -lwsock32
```

## Aviso

Mod no oficial, sin relación con Rebellion. Necesitas tu propia copia de Sniper Elite (Steam). Este repositorio no contiene ningún archivo del juego.

## Créditos

- **Mohammed47107**: idea del proyecto, pruebas, investigación del juego y dirección del mod.
- **Claude (Anthropic)**: asistente de IA; código del plugin e ingeniería inversa del ejecutable, hecho junto al autor.

## Licencia

MIT (ver [LICENSE](LICENSE)).
