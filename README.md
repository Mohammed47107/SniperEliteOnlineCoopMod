# SniperEliteOnlineCoopMod — Sniper Elite (2005, PC Steam): coop online

> [!IMPORTANT]
> **Sin Ultimate ASI Loader el mod no hace nada.** Descarga la versión de 32 bits (x86) [aquí](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) y copia su `dinput8.dll` junto a `SniperElite.exe`.
>
> **The mod does nothing without Ultimate ASI Loader.** Get the 32-bit (x86) version [here](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases) and copy its `dinput8.dll` next to `SniperElite.exe`.

> **Estado: ALPHA.** Se puede jugar la campaña en coop, pero todavía hay errores conocidos. Lo nuevo de las alphas 16, 17 y 18 **solo se ha probado con el anfitrión**; con otras personas debería funcionar, pero está por experimentarse. La lista completa y actualizada está en [PENDIENTES-ONLINE.md](PENDIENTES-ONLINE.md).

Mod que permite jugar la **campaña de Sniper Elite en coop por red**, al estilo "Seamless Coop": cada jugador en su PC y a pantalla completa, como en un jugador.

Es la continuación del coop en pantalla dividida de [SniperEliteLocalCoopMod](https://github.com/Mohammed47107/SniperEliteLocalCoopMod). Usa el mismo plugin (`SniperElite.Coop.asi`), que sigue incluyendo el coop local (**apagado de fábrica desde exp170**: se activa con F9 en el menú o con `Activado=1` en `[Coop]`).

No contiene ni distribuye archivos del juego: todo es código propio.

## Qué funciona (alpha)

- La partida LAN aparece en la lista, el segundo jugador se une y la misión de campaña carga en los dos PC.
- Por Internet sin VPN: el anfitrión abre el puerto UDP 3658 y el que se une pone su IP en `IPHost` (probado entre dos casas).
- Los jugadores aparecen y reaparecen en los puntos de inicio de la misión, como en la campaña.
- Equipo inicial de la campaña según la misión (G43 → SVT → Nagant), con munición, pistola, granadas, botiquines y binoculares.
- El equipo se conserva entre misiones de la misma operación, como en la campaña. Al fallar, se reinicia con el equipo con el que se empezó. Al reaparecer tras morir se vuelve con lo que se llevaba. Si ya se trae equipo, no se suma el inicial.
- Sin la pantalla "Objectives / Click Ready": el Ready se manda solo y al empezar cada nivel se reaparece sin hacer clic (el aviso de reaparecer todavía se ve unos segundos).
- Reanimar al compañero.
- **Coop-IA** (plugin aparte `SniperElite.CoopIA.asi`): los NPC de la misión ven, atacan y mueren como en la campaña, y los bandos enemigos se atacan entre ellos. Los tanques también ven, apuntan y disparan la ametralladora y el cañón.
- **Cámara de bala** para todos a la vez: la partida se congela mientras se ve, como en la campaña. Se activa o desactiva para todos desde el `.ini` del anfitrión.
- **Reglas de la partida** como en el menú Dificultad de la campaña (IA, gravedad, viento, postura, pulsaciones, vaciar pulmón...), configurables en el `.ini` del anfitrión. También el **fuego amigo**, que de fábrica está apagado.
- **Trucos de la campaña** en online (opcional, apagados de fábrica): Reb00, Panzer y Stealth, permitidos por el anfitrión. Ver [Trucos del juego](#trucos-del-juego).
- Plantar TNT, bombas de tiempo y trampas de cable.
- NPC, cinemáticas y bombas de tiempo de la misión. Se pueden completar enteras Karlshorst, Supply Raid, la estación de U-Bahn y Nordsig HW Plant.
- En Evitar los refuerzos (`level04b`) ya se puede llegar a los tanques para ponerles la TNT: se quitó la pared invisible que cortaba el paso.
- Contador de puntos coop.
- Fin de misión: si se falla, se reinicia la misión para todos; si se cumple, todos pasan a la siguiente misión de la campaña (todavía sin pantalla de resumen).
- Sin muros invisibles del coop: cada jugador puede recorrer el mapa por su cuenta.
- Las zonas que en la campaña exigen a "todos los jugadores" se activan con uno.
- Los objetos del mapa (munición, botiquines...) reaparecen al rato de recogerlos, como en el multijugador.
- Más de 2 jugadores (probado con 3 y 4).
- Objetivos como en la campaña: la brújula apunta al objetivo activo, Tab abre el mapa de Inteligencia (objetivos, descripción y posición de los jugadores) y los objetivos cumplidos se marcan para todos.
- HUD de la campaña en online: indicador de camuflaje (0-75 %, cambia según lo oculto que estés), reloj de la brújula con la hora de cada misión, monitor de pulsaciones solo en la mira, números de la lista de objetos recogidos y de la rueda de objetos.
- Minimapa también en la campaña (opcional) y HUD ajustable para pantalla ancha (ver más abajo).
- Cargar cadáveres y heridos vivos al hombro y soltarlos (todavía con alguna animación rara).
- Música dinámica de la campaña (ambiente, combate y siguiente tema): ya no se queda en silencio al acabar el primer tema.
- Los avisos de bajas y bonificaciones ("Silent Kill!", "Long Range Head Shot!"...) se ven como en la campaña, sin sonido y sin cortar la música.
- Pasar de misión sin que el anfitrión eche al jugador 2 mientras carga ("client not in game").
- Intro de la misión para todos: el anfitrión la vuelve a lanzar desde el principio cuando entra el jugador 2.
- Los jugadores no aparecen pegados en los puntos de inicio (también con `Log=0`).
- Mapa ampliado (F1) a 16:9 y con los iconos en su sitio.

Errores conocidos: [PENDIENTES-ONLINE.md](PENDIENTES-ONLINE.md).

## Requisitos

- Sniper Elite de Steam (`SniperElite.exe` original). El plugin comprueba los bytes antes de tocar nada.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) como `dinput8.dll` en la carpeta del juego.
- Los dos jugadores con la misma versión del plugin.
- Para jugar por Internet: abrir el puerto UDP 3658 en el router del anfitrión y poner su IP en `IPHost` (ver [Por Internet sin VPN](#por-internet-sin-vpn)), o una VPN tipo LAN (Radmin VPN, ZeroTier...). GameSpy cerró en 2014; el plugin redirige `*.gamespy.com` para que la búsqueda de partidas LAN vuelva a funcionar.

## Instalación

1. Instala Ultimate ASI Loader (`dinput8.dll`) en la carpeta del juego, si no lo tienes.
2. Descarga el `.zip` de [Releases](../../releases) y descomprímelo en la carpeta del juego (donde está `SniperElite.exe`).
3. Abre el juego una vez para que se cree `scripts\SniperElite.Coop.ini`.

## Cómo jugar

1. En `SniperElite.Coop.ini` de **los dos** jugadores:
   ```ini
   [Online]
   Activado=1
   Nivel=level01a      ; la misma misión en los dos
   ReaparicionObjetos=1 ; los objetos del mapa reaparecen al rato (0 = como en la campaña)
   TiempoReaparicion=50 ; cuánto tardan, en % del tiempo del multijugador (100 = original)
   MusicaCampana=1      ; música dinámica de la campaña (0 = como en el multijugador)
   SonidoAvisos=0       ; 1 = los avisos de bajas suenan y cortan la música, como en el multijugador
   CamaraBala=1         ; cámara de bala para todos (0 = para nadie). Solo cuenta la del anfitrión
   ```
   Los códigos van de `level01a` (Karlshorst, la primera misión) a `level08d`. Con `Log=1`, el registro lista todas las misiones en el orden de la campaña.
2. El anfitrión crea una partida **Deathmatch** (LAN; también por Internet con `IPHost` o una VPN). El plugin la convierte en "Coop Networked Game" con la misión elegida.
3. El otro jugador busca la partida en LAN y se une.
4. Los dos pulsan Ready.

### Reglas de la partida

En `SniperElite.Coop.ini` del **anfitrión**; los demás las reciben solos:

```ini
[ReglasOnline]
Dificultad=2         ; 0 = Novato, 1 = Tirador, 2 = Francotirador, 3 = Sniper Elite, -1 = no tocar nada
; Opcionales: vacío = lo que traiga esa dificultad
DificultadIA=        ; 0 a 3
RadioGranada=        ; 0 = 8 m, 1 = 20 m
Gravedad=            ; 1 = la bala cae con la distancia
Viento=              ; 1 = el viento desvía la bala
Postura=             ; 1 = la postura cambia la puntería
Pulsaciones=         ; 1 = el pulso cambia la puntería
VaciarPulmon=        ; segundos con la mira estable, de 1 a 99
VisorInstantaneo=    ; 1 = sí, 0 = no
FuegoAmigo=          ; 1 = los jugadores y los aliados se pueden herir entre sí (vacío = no)
```

Si actualizas desde una versión anterior, tu `.ini` no tiene esta sección y todo sigue como estaba: añádela para usarla.

### Trucos del juego

Los trucos de la campaña también valen en el coop online. Los permite el **anfitrión** en su `.ini`, para todos los jugadores, y se pueden cambiar con el juego abierto. De fábrica vienen apagados:

```ini
[TrucosOnline]
Reb00=0              ; 1 = página de trucos en el menú de pausa (modo dios, munición, silencio, invisible); cada jugador elige los suyos
Panzer=0             ; 1 = balas explosivas en los rifles con mira
Stealth=0            ; 1 = los enemigos no oyen los disparos de los rifles con mira
```

### Por Internet sin VPN

La búsqueda LAN del juego solo llega a la red local. Con `IPHost`, el plugin del que se une manda esa misma búsqueda también a la IP del anfitrión, y su partida aparece en la lista LAN como si estuviera en casa.

- **Anfitrión:** redirige el puerto **UDP 3658** del router a su PC y permítelo en el Firewall de Windows. Comparte su IP pública (la de una página tipo "cuál es mi IP"). No funciona si su proveedor usa CGNAT (la IP WAN del router no coincide con la pública).
- **El que se une:** en `[Online]`, `IPHost=` con la IP pública del anfitrión (también vale un nombre de DNS dinámico; `:puerto` si no es el 3658). No necesita abrir puertos.

Regla del Firewall de Windows para el anfitrión (PowerShell como administrador), creada desactivada para abrirla solo cuando se juega:

```powershell
New-NetFirewallRule -DisplayName "Sniper Elite coop (UDP 3658)" -Direction Inbound -Protocol UDP -LocalPort 3658 -Program "<carpeta del juego>\SniperElite.exe" -Action Allow -Enabled False
Enable-NetFirewallRule -DisplayName "Sniper Elite coop (UDP 3658)"    # antes de jugar
Disable-NetFirewallRule -DisplayName "Sniper Elite coop (UDP 3658)"   # al terminar
```

Con `Log=1`, `SniperElite.Coop.log` del que se une muestra `red: busqueda tambien a IPHost ...` y, si el anfitrión responde, `red: recibido ... desde <su IP>:3658`.

Teclas de prueba:
- **F11**: suicidio del jugador de esa ventana, por si se queda trabado. No lo hagan los dos a la vez: si mueren los dos, la misión termina.
- **F10** (solo con `Log=1` en `[Coop]`): vuelca el estado del jugador en `SniperElite.Coop.log`, para diagnosticar.
- **F5** / **F7** / **F8** (solo con `Log=1`, en el anfitrión): herramientas de diagnóstico (comprobaciones de red y mensajes entre entidades, colisiones, posición; ver PENDIENTES-ONLINE.md).

Para reportar un error, activa `Log=1` y adjunta `scripts\SniperElite.Coop.log` (y `SniperElite.Coop.2.log`, `.3.log`... si hay varias copias del juego en el mismo PC).

## HUD y pantalla ancha

En `SniperElite.Coop.ini`, la sección `[HUD]` se usa en la campaña y `[HUDOnline]` en el coop online (mismas claves). Se pueden editar con el juego abierto: se releen solas.

- `BrujulaX/BrujulaY` y `ArmaX/ArmaY`: desplazan el grupo de abajo a la izquierda (brújula, camuflaje) y el de abajo a la derecha (arma, munición), en fracción de pantalla.
- `TextoEscalaX`: con arreglos de pantalla ancha 16:9, `0.75`, para que los textos se muevan junto con los dibujos.
- `CamuflajeTextoX/CamuflajeTextoY`: posición del texto del % de camuflaje.
- `Elementos` / `Subelementos`: ajustes por elemento (`vtabla:dx:dy`, o `vtabla@vtablaPadre:dx:dy`); un `dy` grande oculta el elemento.
- `MinimapaCampana=1` (solo en `[HUD]`): minimapa también en la campaña.
- `MapaGrandeX/MapaGrandeY` y `MapaGrandeIconosX/MapaGrandeIconosY` (solo en `[HUDOnline]`): tamaño de la imagen del mapa ampliado (F1; `1.78` la deja en 16:9) y desplazamiento de sus iconos.

Valores probados en 1920×1080 con un arreglo de pantalla ancha (en `[HUDOnline]`; en `[HUD]` lo mismo pero `ArmaY=0.06` y `709ac8:0:5` añadido a `Subelementos` para ocultar el icono de red):

```ini
CamuflajeTextoY=0.32
CamuflajeTextoX=2.55
BrujulaX=-0.22
BrujulaY=0.019
ArmaX=0.088
ArmaY=0.135
TextoEscalaX=0.75
Elementos=709f28:0:5,709f6c:0.09:-0.02,70989c:0.092:0.053,709f9c:0:0.05,709a5c:-0.18:0.17
Subelementos=70a160:0.125:0,70a19c:0.125:0,70a1d8:0.125:0,70a214:0.125:0,709ee0@709a5c:0.97:0
MapaGrandeX=1.78
MapaGrandeY=1
MapaGrandeIconosX=-0.07
MapaGrandeIconosY=0
```

En `[HUD]` (campaña) la lista de objetos recogidos va con `709a5c:0.042:0` y `709ee0@709a5c:1.1:0`: en el online el juego la coloca en otro sitio.

## Compilar

MinGW de 32 bits:

```
gcc -O2 -shared -s -o SniperElite.Coop.asi Coop\coop.c -static-libgcc -lwsock32
gcc -O2 -shared -s -o SniperElite.CoopIA.asi IA\coopia.c -static-libgcc
```

## Aviso

Mod no oficial, sin relación con Rebellion. Necesitas tu propia copia de Sniper Elite (Steam). Este repositorio no contiene ningún archivo del juego.

## Hecho por amor al juego

Este proyecto es **gratuito y sin ánimo de lucro**. Está hecho por aficionados, por puro amor a Sniper Elite: no se vende ni se gana dinero con él.

**Si tienes derechos sobre el juego** y crees que algo de este repositorio cruza un límite, avísanos abriendo un [issue](../../issues), por favor. Lo revisaremos y retiraremos lo que haga falta lo antes posible, sin necesidad de llegar a una reclamación formal (DMCA).

*This is a **free, non-profit** fan project, made purely out of love for Sniper Elite. It is not sold and makes no money. **If you hold rights to the game** and believe anything here crosses a line, please let us know by opening an [issue](../../issues). We will review it and remove whatever is needed as soon as possible, with no need for a formal DMCA claim.*

## Créditos

- **Mohammed47107**: idea del proyecto, pruebas, investigación del juego y dirección del mod.
- **Claude (Anthropic)**: asistente de IA; código del plugin e ingeniería inversa del ejecutable, hecho junto al autor.

## Licencia

MIT (ver [LICENSE](LICENSE)).
