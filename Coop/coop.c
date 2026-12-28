/*
 * SniperElite.Coop.asi  -  Coop local en pantalla dividida para Sniper Elite (2005, PC Steam)
 *
 * Reactiva el modo cooperativo de consola que sigue dentro del ejecutable de PC:
 *   1. Al cargar una mision desde "Single Player Game", pasa el modo de partida de 1 a 2
 *      (2 = coop en pantalla dividida). El juego crea a los dos jugadores por si solo.
 *   2. Da al jugador 2 su propio bloque de controles apuntando al joystick nativo
 *      (que XInputPad alimenta con el mando). El jugador 1 sigue con teclado y raton.
 *   3. Genera, a partir de los archivos del propio usuario, las texturas de mira de
 *      pantalla dividida que la version de PC no incluye (mausermp/naganmp/springmp).
 *
 * No se distribuye ningun archivo del juego. Solo funciona con el SniperElite.exe de Steam:
 * antes de tocar nada se comprueban los bytes de cada funcion.
 *
 * Compilar (MinGW 32 bits):  gcc -O2 -shared -s -o SniperElite.Coop.asi coop.c -static-libgcc
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <share.h>
#include "scopegen.h"

#define COOP_VERSION "1.3-exp180"
static int g_objFrames, g_objRetried, g_objMk;
static volatile DWORD g_gameTid;   /* hilo del juego (para F8) */
static void *g_wallSeen[16];         /* muros del coop ya anotados */
static void *g_seenTrig[512], *g_seenPS[256];   /* zonas y condiciones ya anotadas en el registro */   /* recarga de objetivos (coop en red) */
static void *g_pActors[8];   /* personajes de jugador (servidor) */
static void carry_level_load(void);   /* exp154 */
static int g_csLogs;

/* ---- Direcciones del exe de Steam ---- */
#define ADDR_MODE_CURRENT   0x7e33b0   /* modo de partida actual (1 = un jugador, 2 = coop) */
#define ADDR_MODE_COPY      0x7e39f8   /* copia del modo (0x7e3960 + 0x98) */
#define ADDR_FILE_LOADER    0x440070   /* cargador general de archivos: char f(const char *nombre) */
#define ADDR_GET_CONTROLS   0x628940   /* bloque de controles del jugador local N: DWORD *f(int N) */
#define NUM_SLOTS           54

/* ---- Configuracion ---- */
static char g_dir[MAX_PATH], g_ini[MAX_PATH];
static int  g_enabled = 0, g_toggleKey = VK_F9, g_log = 0;
static int  g_p2Pad = 1;
static int  g_autoAim = 1;      /* 0 = PC, 1 = Lock Target fuerza fijado, 2 = siempre */
static float g_scopeRatio = 0.51f, g_scopeZoom = 1.6f;
static int  g_scopeAtlas = 128;
static int  g_axis[4] = {25, 24, 4, 3};
static int  g_online = 0;
static int  g_onlineMission = -1;
static int  g_itemRespawn = 1;   /* [Online] ReaparicionObjetos */
static int  g_itemRespawnPct = 50;   /* [Online] TiempoReaparicion (% del tiempo del multijugador) */
static void msghide_parse(const char *v);   /* [Online] AvisosOcultos */
static void intro_reset(void);
static struct { DWORD dst; BYTE d[8]; DWORD t, at; int resent, p2; } g_intro;
static int  g_msgSound;   /* [Online] SonidoAvisos */
static char g_hostAddr[128];   /* [Online] IPHost: IP (o nombre) del anfitrion por Internet, sin VPN */
static int  g_campMusic = 1;   /* [Online] MusicaCampana */
static volatile int g_bulletCam = 1;   /* [Online] CamaraBala: solo cuenta la del anfitrion */
static int  g_onlineRules = 4;
/* [HUD] CamuflajeTextoY: altura del texto del % de camuflaje dentro de su recuadro (0x502d7f
 * multiplica la altura del recuadro por 0x7096dc = 0,67). Con arreglos de pantalla ancha el texto
 * puede quedar tapado: subiendo el valor baja el texto. Se relee del ini cada 2 s. */
static float g_camoTextY = 0.67f, g_camoTextX = 1.4f;   /* X: 0x502d42 usa 0x6fb2e8 = 1,4 (compartida) */
/* [HUD] BrujulaX/Y y ArmaX/Y: desplazamiento (en fraccion de pantalla) de los grupos del HUD de abajo a
 * la izquierda (brujula, camuflaje, contadores) y de abajo a la derecha (arma y municion). */
static float g_hudOff[4];
/* [HUD] TextoEscalaX: los textos (elementos sin tamano) se desplazan en unidades de pantalla completa,
 * los dibujos en las de la vista del HUD; con arreglos de pantalla ancha 16:9 hay que poner 0.75 para
 * que se muevan juntos. [HUD] Elementos: ajustes por elemento, "vtabla:dx:dy,..." (vtabla en hex, sin
 * 0x), que se suman a los del grupo; un dy grande lo saca de la pantalla (ocultar). */
static void ini_str(const char *sec, const char *key, const char *def, char *out, int n);
static float g_hudTextScale = 1.f;
/* exp133: [HUDOnline] MapaGrandeX / MapaGrandeY (exp137: solo en el coop en red, nunca en la campana): escala de la imagen del mapa ampliado con F1
 * (0x70a250 dentro del minimapa 0x70a2dc a pantalla completa). Es cuadrada (810 x 810) y con pantalla
 * ancha los iconos se reparten en el ancho 4:3: 1,78 la deja en 16:9. */
static float g_bigMapSX = 1.f, g_bigMapSY = 1.f;
/* exp138: [HUDOnline] MapaGrandeIconosX / MapaGrandeIconosY: desplazamiento (unidades del minimapa)
 * de los iconos del mapa ampliado, ademas de los de Subelementos (pensados para el minimapa pequeno) */
static float g_bigIconDX = 0.f, g_bigIconDY = 0.f;
/* exp139: el minimapa (0x70a2dc) mide la pantalla entera tambien en pequeno (se ve recortado); lo que
 * distingue el mapa ampliado es que la posicion de su imagen (0x70a250, +0x18) no es un numero */
static int g_bigMapOn;

/* exp110: los ajustes del HUD se leen de [HUDOnline] en el coop en red y de [HUD] en lo demas
 * (campana): el juego coloca el HUD distinto en cada caso */
static const char *g_hudSec = "HUD";
/* [HUD] MinimapaCampana: el constructor del HUD (0x50e02f) solo crea el contenedor con el minimapa
 * (0x50c390: brujula de objetivos 0x5095e0 + iconos del radar 0x5087b0 + minimapa 0x50b500) si la
 * partida es en red; con 1 tambien en la campana. */
static int g_minimapSP;
static char __cdecl minimap_isnet(void)
{
    char r = ((char (__cdecl *)(void))0x60d650)();
    return r || g_minimapSP;
}
static struct { DWORD vt, pvt; float dx, dy; } g_hudElem[16], g_hudSub[16];   /* pvt: vtabla del padre (0 = cualquiera) */
static int g_hudElemN, g_hudSubN;
/* [HUD] Subelementos: igual, para elementos que no cuelgan de la raiz (p. ej. los iconos del
 * minimapa: 70a160, 70a19c, 70a1d8, 70a214); el desplazamiento va en unidades del padre */
static int hud_parse_list(const char *key, void *out);
static void hud_parse_elems(void)
{
    g_hudElemN = hud_parse_list("Elementos", g_hudElem);
    g_hudSubN = hud_parse_list("Subelementos", g_hudSub);
}
static int hud_parse_list(const char *key, void *outv)
{
    struct { DWORD vt, pvt; float dx, dy; } *out = outv;
    char v[512], *p;
    int n = 0;
    ini_str(g_hudSec, key, "", v, sizeof v);
    for (p = v; *p && n < 16; ) {
        DWORD vt = strtoul(p, &p, 16), pvt = 0;
        float dx = 0.f, dy = 0.f;
        if (*p == '@') pvt = strtoul(p + 1, &p, 16);
        if (*p == ':') dx = (float)strtod(p + 1, &p);
        if (*p == ':') dy = (float)strtod(p + 1, &p);
        if (vt) { out[n].vt = vt; out[n].pvt = pvt; out[n].dx = dx; out[n].dy = dy; n++; }
        while (*p && *p != ',') p++;
        if (*p == ',') p++;
    }
    return n;
}
static int  g_onlineCampaignLogic = 0;    /* [Online] LogicaCampana */            /* [Online] Reglas: 4 = coop en red, 8 = reglas de Deathmatch */         /* [Online] Mision: indice de mision de campana (-1 = no tocar) */                 /* [Online] Activado: Deathmatch en red -> coop en red (modo 4) */
static char g_onlineLevel[32] = "level01a";   /* camara Y, camara X, mover Y, mover X (indices del motor) */

static FILE *g_logf;
static void logf_(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    if (!g_logf) {
        char p[MAX_PATH];
        snprintf(p, sizeof p, "%sSniperElite.Coop.log", g_dir);
        g_logf = _fsopen(p, "w", _SH_DENYWR);
        {   /* otra copia del juego ya lo tiene abierto (prueba online en un solo PC): .2, .3, .4 */
            int n;
            for (n = 2; !g_logf && n <= 4; n++) {
                snprintf(p, sizeof p, "%sSniperElite.Coop.%d.log", g_dir, n);
                g_logf = _fsopen(p, "w", _SH_DENYWR);
            }
        }
        if (!g_logf) return;
    }
    va_start(ap, fmt); vfprintf(g_logf, fmt, ap); va_end(ap);
    fputc('\n', g_logf); fflush(g_logf);
}

static char *strip_val(char *v)
{
    char *c = strchr(v, ';'), *e;
    if (c) *c = 0;
    e = v + strlen(v);
    while (e > v && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
    while (*v == ' ' || *v == '\t') v++;
    return v;
}

static void ini_str(const char *sec, const char *key, const char *def, char *out, int n)
{
    char tmp[128];
    GetPrivateProfileStringA(sec, key, def, tmp, sizeof tmp, g_ini);
    lstrcpynA(out, strip_val(tmp), n);
}

static float ini_float(const char *sec, const char *key, float def)
{
    char d[32], v[64];
    snprintf(d, sizeof d, "%g", def);
    ini_str(sec, key, d, v, sizeof v);
    return (float)atof(v);
}

/* ---- Botones del joystick nativo (indice del motor = 0x1c1 + n, ver XInputPad) ---- */
static const char *g_btnNames[] = {
    "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "L3", "R3", "LT", "RT",
    "Arriba", "Abajo", "Izquierda", "Derecha", NULL
};
static DWORD parse_button(const char *s)
{
    int i;
    for (i = 0; g_btnNames[i]; i++) if (!_stricmp(s, g_btnNames[i])) return 0x1c1 + i;
    return 0;   /* "Ninguno" o desconocido */
}

/* Acciones del jugador 2: nombre en el .ini, posiciones del bloque de controles, boton por defecto
 * (distribucion de PS2). Las posiciones se averiguaron con el menu "Redefine Controls". */
typedef struct { const char *key; int slots[3]; const char *def; const char *desc; } P2Action;
static const P2Action g_p2Actions[] = {
    {"Disparar",        {18, -1, -1}, "RB",        "R1: disparar"},
    {"Mira",            {16, 36, -1}, "RT",        "R2: mira de francotirador"},
    {"Prismaticos",     {17, -1, -1}, "LT",        "L2: prismaticos"},
    {"FijarObjetivo",   {14, -1, -1}, "LB",        "L1: fijar objetivo"},
    {"Accion",          { 8, 35, -1}, "Y",         "Triangulo: accion / bajar arma"},
    {"Postura",         {10, -1, -1}, "B",         "Circulo: cambio de postura"},
    {"UsarObjeto",      {11, -1, -1}, "A",         "Cruz: usar objeto"},
    {"TomarObjeto",     {37, -1, -1}, "X",         "Cuadrado: tomar / soltar objeto"},
    {"VaciarPulmon",    {39, -1, -1}, "X",         "Cuadrado: vaciar pulmon"},
    {"Recargar",        {19, -1, -1}, "R3",        "R3: recargar"},
    {"ApuntarGranada",  {28, 53, -1}, "L3",        "L3: apuntar granada"},
    {"Mapa",            {20, -1, -1}, "Back",      "Select: mapa / informe"},
    {"Pausa",           {21, -1, -1}, "Start",     "Start: pausa"},
    {"ArmaSiguiente",   {13, -1, -1}, "Arriba",    "cruceta arriba: arma siguiente"},
    {"ArmaAnterior",    {12, -1, -1}, "Abajo",     "cruceta abajo: arma anterior"},
    {"ZoomMas",         {22, -1, -1}, "Arriba",    "cruceta arriba en la mira: zoom +"},
    {"ZoomMenos",       {23, -1, -1}, "Abajo",     "cruceta abajo en la mira: zoom -"},
    {"Inventario",      { 9, -1, -1}, "Izquierda", "abre el inventario (lo usa la macro de cruceta izq/der de XInputPad)"},
    {"MenuObjetoAnterior",  {40, -1, -1}, "Abajo",  "dentro del inventario: objeto anterior (macro)"},
    {"MenuObjetoSiguiente", {41, -1, -1}, "Arriba", "dentro del inventario: objeto siguiente (macro)"},
    {NULL, {0}, NULL, NULL}
};
static DWORD g_p2Buttons[32];

static void write_default_ini(void)
{
    FILE *f = fopen(g_ini, "w");
    int i;
    if (!f) return;
    fprintf(f,
        "; Sniper Elite - Coop local en pantalla dividida (SniperElite.Coop.asi v" COOP_VERSION ")\n"
        "; Uso: con el coop activado, cualquier mision que empieces o cargues desde\n"
        ";      \"Single Player Game\" se juega en pantalla dividida para dos jugadores.\n"
        ";      Jugador 1 = teclado y raton (tus controles normales). Jugador 2 = mando.\n\n"
        "[Coop]\n"
        "Activado=0          ; coop LOCAL en pantalla dividida: 1 = las misiones de un jugador se juegan en coop, 0 = un jugador normal (no afecta al online)\n"
        "TeclaAlternar=F9    ; tecla para activar/desactivar el coop desde el menu (se aplica en la siguiente mision)\n"
        "Log=0               ; 1 = escribir SniperElite.Coop.log para diagnosticar problemas\n\n"
        "[Jugador2]\n"
        "ControlesMando=1    ; 1 = el jugador 2 usa el mando (0 = comparte los controles del jugador 1)\n"
        "; Botones: A B X Y LB RB LT RT L3 R3 Back Start Arriba Abajo Izquierda Derecha Ninguno\n");
    for (i = 0; g_p2Actions[i].key; i++)
        fprintf(f, "%s=%s%*s; %s\n", g_p2Actions[i].key, g_p2Actions[i].def,
                (int)(14 - strlen(g_p2Actions[i].key) - strlen(g_p2Actions[i].def)) > 0 ?
                (int)(14 - strlen(g_p2Actions[i].key) - strlen(g_p2Actions[i].def)) : 1, "", g_p2Actions[i].desc);
    fprintf(f,
        "\n[Autoapuntado]\n"
        "Modo=2              ; 0 = como en PC (sin fijar), 1 = Lock Target (Q / L1) fija el objetivo, 2 = autoapuntado idle siempre activo (como en PS2) + Lock Target fija\n"
        "\n[Online]\n"
        "; EXPERIMENTAL: coop en red, cada jugador en su PC y a pantalla completa.\n"
        "; Ambos jugadores con Activado=1 y el mismo Nivel. El anfitrion crea una partida\n"
        "; Deathmatch (LAN o Internet) y el otro se une: se juega la mision Nivel en coop.\n"
        "Activado=0\n"
        "Nivel=level01a      ; mision a jugar (level01a, level01b, level02a, ...)\n"
        "ReaparicionObjetos=1 ; 1 = los objetos del mapa (municion, botiquines...) reaparecen al rato de recogerlos, como en el multijugador\n"
        "TiempoReaparicion=50 ; tiempo hasta que reaparecen, en %% del tiempo del multijugador (100 = el original)\n"
        "MusicaCampana=1     ; 1 = musica dinamica de la campana (ambiente, combate, siguiente tema); 0 = como en el multijugador (solo el tema inicial)\n"
        "SonidoAvisos=0      ; 1 = los avisos de bajas y bonificaciones cambian la musica como en el multijugador (0 = mudos, como en la campana)\n"
        "CamaraBala=1        ; 1 = camara de bala para todos a la vez (la partida se congela); 0 = nadie. Solo cuenta la del anfitrion; se puede cambiar jugando\n"
        "AvisosOcultos=      ; avisos que no se muestran (tipos en hex, p. ej. 58-62,68-7a: bonificaciones y bajas)\n"
        "IPHost=             ; solo el que se une por Internet sin VPN: IP publica del anfitrion (o nombre; :puerto si no es 3658).\n"
        "                    ; Su partida sale en la busqueda LAN. El anfitrion abre el puerto UDP 3658 en su router.\n"
        "\n[ReglasOnline]\n"
        "; Reglas de la partida del coop en red (las del menu Dificultad de la campana). Solo cuentan las del anfitrion:\n"
        "; los demas las reciben solos. Se leen al crear la partida y al empezar cada mision.\n"
        "Dificultad=2        ; 0 = Novato, 1 = Tirador, 2 = Francotirador, 3 = Sniper Elite, -1 = no tocar nada\n"
        "; Lo de abajo es opcional: vacio = lo que traiga esa dificultad\n"
        "DificultadIA=       ; 0 = muy facil, 1 = facil, 2 = media, 3 = dificil\n"
        "RadioGranada=       ; 0 = Hollywood (8 m), 1 = realista (20 m)\n"
        "Gravedad=           ; 1 = la bala cae con la distancia, 0 = no\n"
        "Viento=             ; 1 = el viento desvia la bala, 0 = no\n"
        "Postura=            ; 1 = la postura cambia la punteria, 0 = no\n"
        "Pulsaciones=        ; 1 = el pulso cambia la punteria, 0 = no\n"
        "VaciarPulmon=       ; segundos que se puede estabilizar la mira (de 1 a 99; el juego usa 25, 17 y 10)\n"
        "VisorInstantaneo=   ; 1 = si, 0 = no (no depende de la dificultad)\n"
        "FuegoAmigo=         ; 1 = los jugadores y los aliados se pueden herir entre si, 0 = no (vacio = no). Se puede cambiar con el juego abierto\n"
        "\n[TrucosOnline]\n"
        "; Trucos del juego en el coop en red, para todos los jugadores a la vez. Solo cuentan los del anfitrion:\n"
        "; los demas los reciben solos. Se pueden cambiar con el juego abierto.\n"
        "Reb00=0             ; 1 = pagina de trucos en el menu de pausa (modo dios, municion, silencio, invisible); cada jugador elige los suyos\n"
        "Panzer=0            ; 1 = balas explosivas en los rifles con mira\n"
        "Stealth=0           ; 1 = los rifles con mira no hacen ruido: los enemigos no oyen los disparos\n"
        "\n[Miras]\n"
        "; Miras de pantalla dividida, generadas desde tus archivos en scripts\\CoopCache\n"
        "Zoom=1.6            ; tamano del visor (mas alto = mas grande, como en PS2)\n"
        "Proporcion=0.51     ; si el visor se ve mas alto que ancho, subelo; si se ve mas ancho, bajalo\n"
        "FilasAtlas=128      ; no tocar\n"
        "\n[HUD]\n"
        "CamuflajeTextoY=0.67 ; altura del texto del %% de camuflaje junto a la brujula (mas alto = mas abajo; util con arreglos de pantalla ancha)\n"
        "CamuflajeTextoX=1.4  ; posicion horizontal de ese texto (mas alto = mas a la derecha)\n"
        "; desplazamiento de los grupos del HUD, en fraccion de pantalla (X negativo = izquierda, Y positivo = abajo)\n"
        "BrujulaX=0\nBrujulaY=0\nArmaX=0\nArmaY=0\n"
        "TextoEscalaX=1      ; con arreglos de pantalla ancha 16:9, 0.75 (para que los textos se muevan junto con los dibujos)\n"
        "Elementos=          ; ajustes por elemento: vtabla:dx:dy separados por comas (709f28 = contador 0(0), 709f6c = icono de balas, 70a060 = municion)\n"
        "Subelementos=       ; igual para elementos internos (iconos del minimapa: 70a160, 70a19c, 70a1d8, 70a214)\n"
        "MinimapaCampana=0   ; 1 = minimapa tambien en la campana (como en el multijugador)\n\n"
        "[HUDOnline]\n"
        "; los mismos ajustes de [HUD] (menos MinimapaCampana), usados en el coop online\n"
        "CamuflajeTextoY=0.67\nCamuflajeTextoX=1.4\nBrujulaX=0\nBrujulaY=0\nArmaX=0\nArmaY=0\nTextoEscalaX=1\nElementos=\nSubelementos=\n"
        "MapaGrandeX=1.78    ; solo online: ancho de la imagen del mapa ampliado (F1): 1.78 = 16:9 con pantalla ancha, 1 = original\n"
        "MapaGrandeY=1       ; solo online: alto de la imagen del mapa ampliado\n"
        "MapaGrandeIconosX=-0.07 ; solo online: mueve los iconos del mapa ampliado (negativo = izquierda)\n"
        "MapaGrandeIconosY=0 ; solo online: idem en vertical (negativo = arriba)\n\n"
        "[Avanzado]\n"
        "; Ejes analogicos del joystick para el jugador 2 (indices del motor)\n"
        "CamaraY=25\nCamaraX=24\nMoverY=4\nMoverX=3\n");
    fclose(f);
}

static int parse_vk(const char *s)
{
    if ((s[0] == 'F' || s[0] == 'f') && atoi(s + 1) >= 1 && atoi(s + 1) <= 12) return VK_F1 + atoi(s + 1) - 1;
    if (!_stricmp(s, "Ninguna") || !*s) return 0;
    if (strlen(s) == 1) return (unsigned char)toupper((unsigned char)s[0]);
    return VK_F9;
}

static void load_config(void)
{
    char v[64];
    int i;
    snprintf(g_ini, sizeof g_ini, "%sSniperElite.Coop.ini", g_dir);
    if (GetFileAttributesA(g_ini) == INVALID_FILE_ATTRIBUTES) write_default_ini();
    g_enabled = GetPrivateProfileIntA("Coop", "Activado", 0, g_ini);
    g_log     = GetPrivateProfileIntA("Coop", "Log", 0, g_ini);
    ini_str("Coop", "TeclaAlternar", "F9", v, sizeof v);
    g_toggleKey = parse_vk(v);
    g_p2Pad   = GetPrivateProfileIntA("Jugador2", "ControlesMando", 1, g_ini);
    g_autoAim = GetPrivateProfileIntA("Autoapuntado", "Modo", 2, g_ini);
    g_online  = GetPrivateProfileIntA("Online", "Activado", 0, g_ini);
    ini_str("Online", "Nivel", "level01a", g_onlineLevel, sizeof g_onlineLevel);
    g_onlineMission = GetPrivateProfileIntA("Online", "Mision", -1, g_ini);
    g_onlineRules = GetPrivateProfileIntA("Online", "Reglas", 4, g_ini);
    g_onlineCampaignLogic = GetPrivateProfileIntA("Online", "LogicaCampana", 0, g_ini);
    g_camoTextY = ini_float("HUD", "CamuflajeTextoY", 0.67f);
    g_camoTextX = ini_float("HUD", "CamuflajeTextoX", 1.4f);
    g_hudOff[0] = ini_float("HUD", "BrujulaX", 0.f); g_hudOff[1] = ini_float("HUD", "BrujulaY", 0.f);
    g_hudOff[2] = ini_float("HUD", "ArmaX", 0.f);    g_hudOff[3] = ini_float("HUD", "ArmaY", 0.f);
    g_hudTextScale = ini_float("HUD", "TextoEscalaX", 1.f);
    g_minimapSP = GetPrivateProfileIntA("HUD", "MinimapaCampana", 0, g_ini);
    hud_parse_elems();
    g_itemRespawn = GetPrivateProfileIntA("Online", "ReaparicionObjetos", 1, g_ini);
    g_itemRespawnPct = GetPrivateProfileIntA("Online", "TiempoReaparicion", 50, g_ini);
    {
        char v[256];
        GetPrivateProfileStringA("Online", "AvisosOcultos", "", v, sizeof v, g_ini);
        msghide_parse(v);
        g_msgSound = GetPrivateProfileIntA("Online", "SonidoAvisos", 0, g_ini);
        g_campMusic = GetPrivateProfileIntA("Online", "MusicaCampana", 1, g_ini);
        g_bulletCam = GetPrivateProfileIntA("Online", "CamaraBala", 1, g_ini) != 0;
        /* exp143: sin el comentario de la linea (GetPrivateProfileString lo deja en el valor) */
        ini_str("Online", "IPHost", "", g_hostAddr, sizeof g_hostAddr);
    }
    if (g_itemRespawnPct < 1 || g_itemRespawnPct > 1000) g_itemRespawnPct = 50;
    for (i = 0; g_p2Actions[i].key; i++) {
        ini_str("Jugador2", g_p2Actions[i].key, g_p2Actions[i].def, v, sizeof v);
        g_p2Buttons[i] = parse_button(v);
    }
    g_scopeZoom  = ini_float("Miras", "Zoom", 1.6f);
    g_scopeRatio = ini_float("Miras", "Proporcion", 0.51f);
    g_scopeAtlas = GetPrivateProfileIntA("Miras", "FilasAtlas", 128, g_ini);
    g_axis[0] = GetPrivateProfileIntA("Avanzado", "CamaraY", 25, g_ini);
    g_axis[1] = GetPrivateProfileIntA("Avanzado", "CamaraX", 24, g_ini);
    g_axis[2] = GetPrivateProfileIntA("Avanzado", "MoverY", 4, g_ini);
    g_axis[3] = GetPrivateProfileIntA("Avanzado", "MoverX", 3, g_ini);
    if (g_scopeZoom < 0.5f || g_scopeZoom > 4.0f) g_scopeZoom = 1.6f;
    if (g_scopeRatio < 0.1f || g_scopeRatio > 2.0f) g_scopeRatio = 0.51f;
}

/* ---- Enganche de funciones (detour con comprobacion de bytes) ---- */
static void *detour(DWORD addr, void *hook, int len, const BYTE *expect)
{
    BYTE *src = (BYTE *)addr, *tr;
    DWORD old;
    if (IsBadReadPtr(src, len) || memcmp(src, expect, len)) { logf_("ERROR: bytes inesperados en %08lx (otra version del exe?)", addr); return NULL; }
    tr = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) return NULL;
    memcpy(tr, src, len);
    tr[len] = 0xE9; *(DWORD *)(tr + len + 1) = (DWORD)(src + len) - (DWORD)(tr + len + 5);
    VirtualProtect(src, len, PAGE_EXECUTE_READWRITE, &old);
    src[0] = 0xE9; *(DWORD *)(src + 1) = (DWORD)hook - (DWORD)(src + 5);
    memset(src + 5, 0x90, len - 5);
    VirtualProtect(src, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), src, len);
    return tr;
}

/* ---- Miras de pantalla dividida ---- */
static char g_scopeCache[3][MAX_PATH];

static void build_scopes(void)
{
    static const char *nm[3] = {"mauser", "nagan", "spring"};
    char game[MAX_PATH], cache[MAX_PATH], src[MAX_PATH], *sl;
    int k;
    lstrcpynA(game, g_dir, sizeof game);           /* ...\scripts\  ->  carpeta del juego */
    game[strlen(game) - 1] = 0;
    if ((sl = strrchr(game, '\\'))) sl[1] = 0;
    snprintf(cache, sizeof cache, "%sCoopCache", g_dir);
    CreateDirectoryA(cache, NULL);
    for (k = 0; k < 3; k++) {
        snprintf(src, sizeof src, "%sGraphics\\HUD\\%spc.dds", game, nm[k]);
        snprintf(g_scopeCache[k], MAX_PATH, "%s\\%smp_%d_%d_%d.dds", cache, nm[k],
                 (int)(g_scopeRatio * 1000 + 0.5f), (int)(g_scopeZoom * 100 + 0.5f), g_scopeAtlas);
        if (make_squeezed_scope(src, g_scopeCache[k], g_scopeRatio, g_scopeAtlas, g_scopeZoom))
            logf_("mira %s: %s", nm[k], g_scopeCache[k]);
        else { logf_("mira %s: no se pudo generar", nm[k]); g_scopeCache[k][0] = 0; }
    }
}

/* El juego pide xxxmp (mira de pantalla dividida, inexistente en PC): devolver la generada,
 * o si no se pudo generar, la de pantalla completa xxxpc. */
static int scope_redirect(const char *in, char *out, int outsz)
{
    static const char *names[3] = {"mausermp", "naganmp", "springmp"};
    char low[MAX_PATH];
    const char *hit;
    int i;
    if (!in) return 0;
    lstrcpynA(low, in, sizeof low);
    CharLowerA(low);
    for (i = 0; i < 3; i++) {
        if (!(hit = strstr(low, names[i]))) continue;
        if (g_scopeCache[i][0]) { lstrcpynA(out, g_scopeCache[i], outsz); return 1; }
        lstrcpynA(out, in, outsz);
        i = (int)(hit - low) + (int)strlen(names[i]) - 2;
        out[i] = 'p'; out[i + 1] = 'c';
        return 1;
    }
    return 0;
}

/* ---- Cargador de archivos: activar el coop y redirigir miras ---- */
typedef char (__cdecl *PFN_LOAD)(const char *);
static PFN_LOAD oLoad;
static volatile int g_enabledNow;

static int level_redirect(const char *in, char *out, int outsz);
static char __cdecl hkLoad(const char *name)
{
    char alt[MAX_PATH];
    if (name) {
        int isLevel = strstr(name, "nvironment") && (strstr(name, "level") || strstr(name, "Level"));
        int isMenu  = strstr(name, "nvironment") && (strstr(name, "frontend") || strstr(name, "FrontEnd"));
        DWORD *mode = (DWORD *)ADDR_MODE_CURRENT, *copy = (DWORD *)ADDR_MODE_COPY;
        if (isLevel && g_enabledNow && *mode == 1) {
            *mode = 2; *copy = 2;
            logf_("coop activado al cargar %s", name);
        } else if (isLevel && !g_enabledNow && *mode == 2) {
            *mode = 1; *copy = 1;
            logf_("coop desactivado: %s en un jugador", name);
        } else if (isMenu && *mode == 2) {
            *mode = 1; *copy = 1;   /* volver al menu: restaurar un jugador */
            logf_("vuelta al menu: modo un jugador");
        }
        if (scope_redirect(name, alt, sizeof alt)) { logf_("mira: %s -> %s", name, alt); name = alt; }
        else if (level_redirect(name, alt, sizeof alt)) { logf_("online: mapa %s -> %s", name, alt); name = alt; }
        if (strstr(name, "nvironment")) {
            memset(g_pActors, 0, sizeof g_pActors);
            g_objFrames = 0; g_objRetried = 0; g_objMk = 0;
            memset(g_seenTrig, 0, sizeof g_seenTrig);
            memset(g_wallSeen, 0, sizeof g_wallSeen);
            memset(g_seenPS, 0, sizeof g_seenPS);
            g_csLogs = 0;
            intro_reset();   /* exp130 */
            carry_level_load();   /* exp154 */
        }
        if (strstr(name, "nvironment"))
            logf_("carga %s (modo %lu, mision actual %ld)", name, *(DWORD *)ADDR_MODE_CURRENT, *(LONG *)0x757530);
        if (g_log && isMenu) {   /* diagnostico: tabla de misiones (0x757538, 40 bytes por mision) */
            static int dumped;
            int i, k;
            if (!dumped) {
                dumped = 1;
                for (i = 0; i < 64; i++) {
                    DWORD *e = (DWORD *)(0x757538 + i * 40);
                    char line[400]; int len = 0;
                    if (!e[0] && !e[1] && !e[2]) continue;
                    len = snprintf(line, sizeof line, "mision %d:", i);
                    for (k = 0; k < 10; k++) {
                        const char *str = (const char *)e[k];
                        if (e[k] > 0x400000 && !IsBadReadPtr(str, 4) && isprint((unsigned char)str[0]) && isprint((unsigned char)str[1]))
                            len += snprintf(line + len, sizeof line - len, " \"%.40s\"", str);
                        else len += snprintf(line + len, sizeof line - len, " %lx", e[k]);
                    }
                    logf_("%s", line);
                }
            }
        }
    }
    return oLoad(name);
}

/* ---- Coop en red (EXPERIMENTAL) ----
 * Modo 4 = "Coop Networked Game": el codigo de los jugadores lo trata como coop (comprueba 4 o 2),
 * pero en PC no hay menu para elegirlo. Con [Online] Activado=1, una partida Deathmatch (modo 8)
 * se convierte en modo 4 y el mapa multijugador (mp_xx) se cambia por la mision elegida.
 *   0x60d340 SetGameModeType(int)                  (cliente: "GAME client: Game mode RESET")
 *   0x60d360 CopiarDatosModo(datos 0x5f4 bytes)    (servidor: "GAME SERVER: Game mode RESET")
 *   0x60d390 SetGameMode(datos 0x9c bytes, ajustes) (cliente: "Received NEW SERVER SETTINGS")
 * El modo va en datos+0x98. */
#define MODE_DEATHMATCH 8
#define MODE_COOP_NET   4
typedef void (__cdecl *PFN_SETTYPE)(DWORD);
typedef void (__cdecl *PFN_COPYALL)(BYTE *);
typedef void (__cdecl *PFN_SETMODE)(BYTE *, void *);
static PFN_SETTYPE oSetType; static PFN_COPYALL oCopyAll; static PFN_SETMODE oSetMode;
static BYTE g_modeBuf[0x5f4], g_modeBuf2[0x9c];

/* Tabla de misiones 0x757538 (40 bytes cada una, +0 = nombre "level01a"). level01a = 2. */
static int mission_is_mp(int idx)
{
    const char *str;
    if (idx < 0 || idx >= 64) return 1;
    str = *(const char **)(0x757538 + idx * 40);
    return !str || IsBadReadPtr(str, 4) || !_strnicmp(str, "mp", 2);
}
static int mission_by_name(const char *nm)
{
    int i;
    if (g_onlineMission >= 0) return g_onlineMission;
    for (i = 0; i < 64; i++) {
        const char *str = *(const char **)(0x757538 + i * 40);
        if (str && !IsBadReadPtr(str, 4) && !_stricmp(str, nm)) return i;
    }
    return -1;
}

/* exp172: reglas de la partida (menu "Dificultad" de la campana) en el coop en red. Bloque de opciones del
 * modo (+0x9c del objeto 0x7e3318): +0 preset (puntos), +4 estructura de dificultad (0x60dbf0): +0 preset,
 * +4 dificultad de la IA 0-3, +8 granada realista, +9 (sin uso conocido), +0xa gravedad, +0xb viento,
 * +0xc postura, +0xd pulsaciones, +0xe visor instantaneo, +0x10 segundos de vaciar pulmon. Presets del
 * juego: 0x75db68 (4 x 20 bytes; 0x60eb30 los aplica sin tocar el visor). El servidor manda el bloque
 * entero a los clientes (mensaje 0x8032 -> SetGameMode 0x60d390): solo cuenta el ini del anfitrion.
 * 0x7e3960 = copia "pendiente", que 0x617660 pone en uso al empezar cada ronda y reenvia si cambio. */
#define RULES_SEC "ReglasOnline"
static const char *g_ruleName[4] = {"Novato", "Tirador", "Francotirador", "Sniper Elite"};
static int rule_int(const char *key, int lo, int hi)   /* -1 = vacio o no valido: lo que diga la dificultad */
{
    char v[32];
    int n;
    ini_str(RULES_SEC, key, "", v, sizeof v);
    if (!v[0]) return -1;
    if (hi == 1 && (v[0] == 's' || v[0] == 'S')) return 1;
    if (hi == 1 && (v[0] == 'n' || v[0] == 'N')) return 0;
    n = atoi(v);
    if (((v[0] < '0' || v[0] > '9') && v[0] != '-') || n < lo || n > hi) {
        if (strcmp(v, "-1")) logf_("reglas: %s=%s no vale (de %d a %d); se deja lo de la dificultad", key, v, lo, hi);
        return -1;
    }
    return n;
}
static void rules_log(const char *when, const BYTE *o)
{
    int d = *(const int *)(o + 4), ia = *(const int *)(o + 8);
    if (!g_log) return;
    logf_("reglas (%s): dificultad %d %s, IA %d, granada %s, gravedad %d, viento %d, postura %d, pulsaciones %d, vaciar pulmon %d, visor instantaneo %d, fuego amigo %.0f %%",
          when, d, d >= 0 && d < 4 ? g_ruleName[d] : "?", ia, o[0xc] ? "realista 20 m" : "Hollywood 8 m",
          o[0xe], o[0xf], o[0x10], o[0x11], *(const int *)(o + 0x14), o[0x12], *(const float *)(o + 0xe4) * 100.f);
}
/* exp178: fuego amigo. Es la opcion "Dano por fuego amigo" del multijugador: un numero de 0 a 1 en +0xe4 del bloque
 * (0x60ea70), que multiplica el dano a los del mismo bando en 0x5251a8 (servidor). En el coop en red vale 0. */
static volatile int g_ffIni = -1;   /* -1 = sin definir */
static int ff_ini(void)
{
    char v[16];
    ini_str(RULES_SEC, "FuegoAmigo", "", v, sizeof v);
    return v[0] == '1' || v[0] == 's' || v[0] == 'S' ? 1 : v[0] == '0' || v[0] == 'n' || v[0] == 'N' ? 0 : -1;
}
static void rules_apply(BYTE *o, const char *when)   /* o = bloque de opciones del modo */
{
    static const struct { const char *key; int off; } flag[] = {
        {"RadioGranada", 0xc}, {"Gravedad", 0xe}, {"Viento", 0xf}, {"Postura", 0x10}, {"Pulsaciones", 0x11}, {"VisorInstantaneo", 0x12},
    };
    int d = rule_int("Dificultad", 0, 3), v, i;
    rules_log("antes", o);
    if (d >= 0) {
        BYTE scope = o[0x12];
        *(int *)o = d;
        memcpy(o + 4, (const BYTE *)0x75db68 + d * 20, 20);
        o[0x12] = scope;
    }
    if ((v = rule_int("DificultadIA", 0, 3)) >= 0) *(int *)(o + 8) = v;
    if ((v = rule_int("VaciarPulmon", 1, 99)) >= 0) *(int *)(o + 0x14) = v;
    for (i = 0; i < (int)(sizeof flag / sizeof flag[0]); i++)
        if ((v = rule_int(flag[i].key, 0, 1)) >= 0) o[flag[i].off] = (BYTE)v;
    if ((v = g_ffIni = ff_ini()) >= 0) *(float *)(o + 0xe4) = (float)v;   /* exp178 */
    rules_log(when, o);
}
/* exp175: trucos del juego en el coop en red (Reb00, Panzer y Stealth). En la campana los da el nombre del
 * perfil (0x611850 -> perfil+0xe28: 1 panzer, 2 stealth, 8 reb00) y las consultas dicen que no en red.
 * Aqui los da el ini del anfitrion y viajan en el byte +9 de la estructura de dificultad (0x7e33c1, que el
 * juego no lee), con la marca 0xa0 para no confundirlo con el valor de los presets (0 o 1). */
#define CHEAT_PANZER 1
#define CHEAT_STEALTH 2
#define CHEAT_REB00 8
static void cheats_log(const char *when, const BYTE *o)
{
    int b = (o[0xd] & 0xf0) == 0xa0 ? o[0xd] & 0xf : 0;
    if (g_log) logf_("trucos (%s): Reb00 %d, Panzer %d, Stealth %d", when, (b & CHEAT_REB00) != 0, (b & CHEAT_PANZER) != 0, (b & CHEAT_STEALTH) != 0);
}
static volatile int g_cheatIni;   /* exp177: lo que pide el ini, releido cada 0,5 s */
static int cheats_ini(void)
{
    return (GetPrivateProfileIntA("TrucosOnline", "Panzer", 0, g_ini) == 1 ? CHEAT_PANZER : 0)
         | (GetPrivateProfileIntA("TrucosOnline", "Stealth", 0, g_ini) == 1 ? CHEAT_STEALTH : 0)
         | (GetPrivateProfileIntA("TrucosOnline", "Reb00", 0, g_ini) == 1 ? CHEAT_REB00 : 0);
}
/* lo que quiere el anfitrion ahora: el ini y, ademas, lo que contesten las consultas del propio juego en su PC */
static int cheats_want(void)
{
    return g_cheatIni | (((char (__cdecl *)(void))0x60d8b0)() ? CHEAT_PANZER : 0) | (((char (__cdecl *)(void))0x60d990)() ? CHEAT_STEALTH : 0);
}
static void cheats_apply(BYTE *o, const char *when)   /* o = bloque de opciones del modo */
{
    int b;
    g_cheatIni = cheats_ini();
    b = cheats_want();
    if (b) o[0xd] = (BYTE)(0xa0 | b);
    else if ((o[0xd] & 0xf0) == 0xa0) o[0xd] = 0;
    cheats_log(when, o);
}
/* 0x617660(ajustes, 1): el servidor pone en uso los ajustes pendientes al empezar una ronda */
static char __cdecl rules_round(BYTE *set, int full)
{
    if (g_online && g_onlineRules == MODE_COOP_NET && *(BYTE *)0x804a14 && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET &&
        (DWORD)set == 0x7e3960 && *(DWORD *)(set + 0x98) == MODE_COOP_NET) {
        rules_apply(set + 0x9c, "nueva ronda");
        cheats_apply(set + 0x9c, "nueva ronda");   /* exp175 */
    }
    return ((char (__cdecl *)(BYTE *, int))0x617660)(set, full);
}

static void __cdecl hkSetType(DWORD m)
{
    if (g_online && m == MODE_DEATHMATCH) { logf_("online: tipo de partida 8 -> %d", g_onlineRules); m = g_onlineRules; }
    oSetType(m);
}
static void __cdecl hkCopyAll(BYTE *d)
{
    if (g_online && d && !IsBadReadPtr(d, sizeof g_modeBuf) && *(DWORD *)(d + 0x98) == MODE_DEATHMATCH) {
        memcpy(g_modeBuf, d, sizeof g_modeBuf);
        *(DWORD *)(g_modeBuf + 0x98) = g_onlineRules;
        {
            int cur = *(LONG *)(g_modeBuf + 0x90), mi = mission_is_mp(cur) ? mission_by_name(g_onlineLevel) : cur;
            logf_("online (servidor): mision %d -> %d", cur, mi);
            if (mi >= 0) *(LONG *)(g_modeBuf + 0x90) = mi;
        }
        logf_("online (servidor): partida Deathmatch -> coop en red, mision %s", g_onlineLevel);
        d = g_modeBuf;
    }
    if (g_online && g_onlineRules == MODE_COOP_NET && d && !IsBadReadPtr(d, sizeof g_modeBuf) && *(DWORD *)(d + 0x98) == MODE_COOP_NET) {
        if (d != g_modeBuf) { memcpy(g_modeBuf, d, sizeof g_modeBuf); d = g_modeBuf; }
        rules_apply(g_modeBuf + 0x9c, "anfitrion");   /* exp172 */
        cheats_apply(g_modeBuf + 0x9c, "anfitrion");   /* exp175 */
    }
    oCopyAll(d);
}
static void __cdecl hkSetMode(BYTE *d, void *blk)
{
    if (g_online && d && !IsBadReadPtr(d, sizeof g_modeBuf2) && *(DWORD *)(d + 0x98) == MODE_DEATHMATCH) {
        memcpy(g_modeBuf2, d, sizeof g_modeBuf2);
        *(DWORD *)(g_modeBuf2 + 0x98) = g_onlineRules;
        {
            int cur = *(LONG *)(g_modeBuf2 + 0x90), mi = mission_is_mp(cur) ? mission_by_name(g_onlineLevel) : cur;
            if (mi >= 0) *(LONG *)(g_modeBuf2 + 0x90) = mi;
        }
        logf_("online (cliente): ajustes del servidor Deathmatch -> coop en red, mision %s", g_onlineLevel);
        d = g_modeBuf2;
    }
    if (g_log && d && !IsBadReadPtr(d, 0x9c)) logf_("online: SetGameMode modo=%lu", *(DWORD *)(d + 0x98));
    if (d && blk && !IsBadReadPtr(d, 0x9c) && !IsBadReadPtr(blk, 0x20) && *(DWORD *)(d + 0x98) == MODE_COOP_NET) {
        rules_log("recibidas del anfitrion", (const BYTE *)blk);   /* exp172 */
        cheats_log("recibidos del anfitrion", (const BYTE *)blk);   /* exp175 */
    }
    oSetMode(d, blk);
}

/* 0x44afa0 = tipo de partida ("gametypeid") de un servidor de la lista. Los menus solo tienen
 * nombre para 8/16/64; con 4 el texto queda sin inicializar y el juego crashea al pulsar Join.
 * En los menus del cliente, el coop en red se muestra como DM. */
typedef int (__cdecl *PFN_SBTYPE)(int);
static PFN_SBTYPE oSbType;
static int __cdecl hkSbType(int idx)
{
    int t = oSbType(idx);
    if (g_online && t == MODE_COOP_NET) t = MODE_DEATHMATCH;
    return t;
}

/* 0x56b0a0 = estado del jugador local (thiscall, arg estado; guardado en +0x28c):
 * 0 jugando, 1 espectador, 2-5 muerte/reaparicion. En coop en red nadie pasa del 1 al 0
 * (en campana el jugador ya empieza vivo), asi que se cambia "espectador" por "jugando". */
static void *g_lastLocal, *g_lastActor;   /* para el volcado con F10 */
/* personajes de jugador vistos por el servidor (0x56e0b0), para no aparecer encima de otro */
static void note_player_actor(void *a)
{
    int i, fre = -1;
    if (!a) return;
    for (i = 0; i < 8; i++) { if (g_pActors[i] == a) return; if (!g_pActors[i] && fre < 0) fre = i; }
    if (fre >= 0) g_pActors[fre] = a;
}
typedef void (__fastcall *PFN_PSTATE)(void *, void *, int);
static PFN_PSTATE oPState;
static int g_stateLogs;
static void __fastcall hkPState(void *self, void *unused, int st)
{
    int before = self && !IsBadReadPtr((BYTE *)self + 0x28c, 4) ? *(int *)((BYTE *)self + 0x28c) : -1;
    int orig = st;
    g_lastLocal = self;
    if (g_stateLogs < 300 && before != st) {
        g_stateLogs++;
        logf_("estado del jugador %p: %d -> %d%s [desde %p]", self, before, st, orig != st ? " (espectador evitado)" : "",
              __builtin_return_address(0));
    }
    oPState(self, unused, st);
}

/* 0x566a00 ShouldUseSpectatorMode (thiscall): "si" en partidas en red mientras el estado del
 * jugador no es "vivo". En el coop local siempre es "no" (no es partida en red) y cada jugador
 * controla su personaje desde el inicio; en coop en red se hace igual. */
typedef char (__fastcall *PFN_SPEC)(void *, void *);
static PFN_SPEC oSpec;
static char __fastcall hkSpec(void *self, void *unused)
{
    char r = oSpec(self, unused);
    if (r && g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        static int n;
        if (n++ < 3) logf_("online: modo espectador evitado para %p", self);
        r = 0;
    }
    return r;
}

/* 0x56e0b0 = estado del personaje en el SERVIDOR (thiscall, arg estado; en +0x2e0), que se
 * replica a los clientes: 0 inicial, 1 espectador, 2 vivo, 3 muriendo, 4 muerto, 5 esperando.
 * Al empezar la ronda el servidor pone a todos en 1; en Deathmatch "Ready" los pasa a 2.
 * En coop en red nadie lo hace: se pasa directamente a 2. */
typedef char (__cdecl *PFN_SPAWN)(void *, int);
static PFN_SPAWN oSpawn;
typedef void (__fastcall *PFN_ASTATE)(void *, void *, int);
static PFN_ASTATE oAState;
/* exp154: equipo entre misiones de la misma operacion, como en la campana. El personaje del servidor
 * recibe el equipo de la mision al crearse (0x56f6dd -> 0x56d4b0) en su sistema de armas (+0x1e8);
 * dar un objeto ahi (metodo +0x10 = 0x519c90: tipo, cantidad, modo, -1) se le avisa al jugador
 * (0x518a10, mensaje 0x800f). 0x510fa0(tipo) sobre sistema+8 = cuantos tiene; 0x517ff0 = arma en la mano.
 * Al cumplir la mision (anfitrion) se guarda lo de cada jugador (por su numero, +8). Si la siguiente es
 * de la misma operacion (mismo "levelNN"), al crearse en ella no recibe el equipo de la mision sino lo
 * guardado, cuando pasa a vivo (1 -> 2). Si se falla, el reinicio vuelve a dar el equipo con el que se
 * empezo. Mapa elegido en el menu u otra operacion: equipo de la mision. */
#define CARRY_TYPES 40
typedef struct { int valid, hand; int n[CARRY_TYPES]; } CarryInv;
static struct { int state; long mission; CarryInv p[4]; } g_carry;   /* state: 0 nada, 1 armado, 2 activo en este nivel */
static CarryInv g_lvlStart[4];   /* con que empezo cada jugador este nivel, si fue equipo guardado */
static int g_lvlStartOk;
static struct { void *actor; CarryInv inv; DWORD restoreAt; } g_respInv[8];   /* exp155 */
static void *g_carryWait[8];     /* personajes creados sin equipo, esperando pasar a vivo */
static const char *mission_name(long m)
{
    const char *nm;
    if (m < 0 || m >= 64) return NULL;
    nm = *(const char **)(0x757538 + m * 40);
    return nm && !IsBadReadPtr(nm, 8) ? nm : NULL;
}
static int same_operation(long a, long b)
{
    const char *x = mission_name(a), *y = mission_name(b);
    return x && y && !_strnicmp(x, "level", 5) && !_strnicmp(x, y, 7);
}
/* exp179: un arma de cada tipo. En red el juego pone un tope por tipo (0x511420) al sumar al inventario (0x512020),
 * pero el coop se lo quita (0x51207a responde "no es en red") para poder llevar la municion de la campana, y
 * entonces dar dos veces el mismo fusil deja dos. El tope vuelve solo para estos tipos, que en red valen 1:
 * cuchillo, prismaticos, fusiles 19-21, pistolas, subfusiles, ametralladoras, Panzerschreck y manos vacias. */
static int one_only(int t)
{
    return t == 12 || t == 17 || (t >= 19 && t <= 27) || t == 29 || t == 35;
}
__attribute__((used)) static int __cdecl inv_cap(int type)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) return one_only(type);
    return ((char (__cdecl *)(void))0x60d650)() != 0;
}
void inv_cap_stub(void);   /* 0x51207a: ebx = tipo de objeto */
__asm__(".text\n_inv_cap_stub:\n\tpushl %ebx\n\tcall _inv_cap\n\taddl $4, %esp\n\tret\n");
static int inv_count(BYTE *ws, int t) { return ((int (__fastcall *)(void *, void *, int))0x510fa0)(ws + 8, NULL, t); }
static void carry_snapshot(void *actor, CarryInv *c)
{
    BYTE *ws = actor && !IsBadReadPtr((BYTE *)actor + 0x1e8, 4) ? *(BYTE **)((BYTE *)actor + 0x1e8) : NULL;
    int t;
    memset(c, 0, sizeof *c);
    if (!ws || IsBadReadPtr(ws, 0xf0)) return;
    for (t = 1; t < CARRY_TYPES; t++) {
        c->n[t] = inv_count(ws, t);
        if (one_only(t) && c->n[t] > 1) c->n[t] = 1;   /* exp179 */
    }
    c->hand = ((int (__fastcall *)(void *))0x517ff0)(ws);
    c->valid = 1;
}
/* exp179 (idea del usuario): se da solo lo que falte. Lo que el personaje ya lleva no se repite, y si ya lleva un
 * fusil de francotirador (19-21) no entra otro distinto. Devuelve cuantos tipos se dieron. */
static int carry_give(void *actor, const CarryInv *c)
{
    BYTE *ws = *(BYTE **)((BYTE *)actor + 0x1e8);
    void **vt;
    int t, now, given = 0, had = 0, sniper;
    if (!ws || IsBadReadPtr(ws, 0xf0)) return 0;
    vt = *(void ***)ws;
    sniper = inv_count(ws, 19) + inv_count(ws, 20) + inv_count(ws, 21);
    for (t = 1; t < CARRY_TYPES; t++) if (c->n[t] > 0) {
        now = inv_count(ws, t);
        if (now >= c->n[t] || (t >= 19 && t <= 21 && sniper)) { had++; continue; }
        ((void (__fastcall *)(void *, void *, int, int, int, int))vt[4])(ws, NULL, t, c->n[t] - now, t == c->hand ? 4 : -1, -1);
        given++;
    }
    logf_("equipo: personaje %p (jugador %d) recibe el equipo guardado (%d tipos, %d ya los llevaba, en la mano %d)",
          actor, *(int *)((BYTE *)actor + 8), given, had, c->hand);
    return given;
}
/* llamado al cumplir o fallar la mision en el anfitrion, antes de pasar a la siguiente */
static void carry_mission_end(int ok, long cur, long next)
{
    int i;
    memset(&g_carry, 0, sizeof g_carry);
    if (ok && next != cur && same_operation(cur, next)) {
        for (i = 0; i < 8; i++) {
            void *a = g_pActors[i];
            int slot;
            if (!a || IsBadReadPtr((BYTE *)a + 0x2e0, 4)) continue;
            slot = *(int *)((BYTE *)a + 8);
            if (slot < 0 || slot >= 4) continue;
            carry_snapshot(a, &g_carry.p[slot]);
            if (g_carry.p[slot].valid)
                logf_("equipo: jugador %d guardado al terminar (fusil 19-21: %d/%d/%d, mun. rifle %d, pistola %d, en la mano %d)", slot,
                      g_carry.p[slot].n[19], g_carry.p[slot].n[20], g_carry.p[slot].n[21], g_carry.p[slot].n[2],
                      g_carry.p[slot].n[1], g_carry.p[slot].hand);
        }
        g_carry.state = 1;
    } else if (!ok && next == cur && g_lvlStartOk) {
        memcpy(g_carry.p, g_lvlStart, sizeof g_carry.p);
        g_carry.state = 1;
        logf_("equipo: reinicio de la mision con el equipo con el que se empezo");
    }
    g_carry.mission = next;
    logf_("equipo: mision %ld -> %ld, %s", cur, next, g_carry.state ? "se conserva el equipo" : "equipo de la mision");
}
/* en cada carga de nivel */
static BYTE *volatile g_wpCarN, *volatile g_wpBodyN;   /* ver F8 */
static void carry_level_load(void)
{
    g_wpCarN = g_wpBodyN = NULL;   /* exp180: si no, F8 vigilaba a quien cargo un cuerpo en la mision anterior */
    memset(g_carryWait, 0, sizeof g_carryWait);
    memset(g_respInv, 0, sizeof g_respInv);
    g_lvlStartOk = 0;
    if (g_carry.state == 1) {
        g_carry.state = 2;
        memcpy(g_lvlStart, g_carry.p, sizeof g_lvlStart);
        g_lvlStartOk = 1;
    } else g_carry.state = 0;
}
static void __fastcall carry_default_loadout(void *actor)
{
    int i;
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && g_carry.state == 2 &&
        *(long *)0x757530 == g_carry.mission) {
        for (i = 0; i < 8; i++) if (!g_carryWait[i]) { g_carryWait[i] = actor; break; }
        if (i < 8) { logf_("equipo: personaje %p creado sin el equipo de la mision (espera el guardado)", actor); return; }
    }
    ((void (__fastcall *)(void *))0x56d4b0)(actor);
}
/* exp155: equipo al reaparecer. Mientras cada personaje esta vivo (estado 2, vida > 0) el anfitrion
 * anota cada segundo lo que lleva; al volver a vivo desde muriendo/muerto/esperando (3/4/5) se le
 * devuelve, 0,5 s despues, lo que le falte respecto de esa nota (si conservo algo, solo la diferencia). */
static int resp_slot(void *a, int create)
{
    int i, fre = -1;
    for (i = 0; i < 8; i++) { if (g_respInv[i].actor == a) return i; if (!g_respInv[i].actor && fre < 0) fre = i; }
    if (create && fre >= 0) { memset(&g_respInv[fre], 0, sizeof g_respInv[fre]); g_respInv[fre].actor = a; return fre; }
    return -1;
}
static float actor_health(void *a)
{
    BYTE *b = (BYTE *)a, *v;
    if (IsBadReadPtr(b, 8)) return 0.f;
    v = *(BYTE **)(b + 4);
    if (!v || IsBadReadPtr(v, 12)) return 0.f;
    if (IsBadReadPtr(b + *(int *)(v + 8) + 0x30, 4)) return 0.f;
    return *(float *)(b + *(int *)(v + 8) + 0x30);
}
/* exp179 (diagnostico, Log=1): el inventario del jugador de este PC (jugador local +0x34) se llena con los avisos del
 * servidor; si no dice lo mismo que el del servidor durante 2 s, se anota que tipos difieren */
static void inv_compare(void *actor)
{
    static DWORD lastSig, candSig;
    static int logs, same;
    BYTE *p = ((BYTE *(__cdecl *)(int))0x4a1660)(0), *a = (BYTE *)actor, *v, *ws, *lw;
    char buf[300];
    DWORD sig = 0;
    int t, len = 0;
    if (logs >= 40 || !p || IsBadReadPtr(p, 0x78) || IsBadReadPtr(a + 4, 4)) return;
    v = *(BYTE **)(a + 4);
    if (IsBadReadPtr(v, 12) || IsBadReadPtr(a + *(int *)(v + 4) + 8, 4) || *(DWORD *)(a + *(int *)(v + 4) + 8) != *(DWORD *)(p + 4)) return;
    ws = *(BYTE **)(a + 0x1e8); lw = *(BYTE **)(p + 0x34);
    if (!ws || !lw || IsBadReadPtr(ws, 0xf0) || IsBadReadPtr(lw, 0xf0)) return;
    buf[0] = 0;
    for (t = 1; t < 39; t++) {
        int s = inv_count(ws, t), l = inv_count(lw, t);
        if (s == l) continue;
        sig = sig * 31 + t * 4099 + s * 67 + l;
        if (len < (int)sizeof buf - 30) len += snprintf(buf + len, sizeof buf - len, " %d:%d/%d", t, s, l);
    }
    if (sig != candSig) { candSig = sig; same = 0; return; }
    if (++same < 2 || sig == lastSig) return;
    lastSig = sig; logs++;
    logf_(sig ? "equipo: el inventario de este PC no coincide con el del servidor (tipo:servidor/PC)%s"
              : "equipo: el inventario de este PC vuelve a coincidir con el del servidor%s", buf);
}
static void resp_inv_tick(void)
{
    static DWORD last;
    int i;
    if (!*(BYTE *)0x804a14) return;   /* solo el anfitrion (servidor) */
    for (i = 0; i < 8; i++) {
        void *a = g_respInv[i].actor;
        if (a && g_respInv[i].restoreAt && (int)(GetTickCount() - g_respInv[i].restoreAt) >= 0) {
            g_respInv[i].restoreAt = 0;
            if (!IsBadReadPtr((BYTE *)a + 0x2e0, 4) && *(int *)((BYTE *)a + 0x2e0) == 2 && g_respInv[i].inv.valid)
                carry_give(a, &g_respInv[i].inv);
        }
    }
    if (GetTickCount() - last < 1000) return;
    last = GetTickCount();
    for (i = 0; i < 8; i++) {
        void *a = g_pActors[i];
        int k;
        if (!a || IsBadReadPtr((BYTE *)a + 0x2e0, 4) || *(int *)((BYTE *)a + 0x2e0) != 2 || actor_health(a) <= 0.f) continue;
        k = resp_slot(a, 1);
        if (k >= 0 && !g_respInv[k].restoreAt) carry_snapshot(a, &g_respInv[k].inv);
        if (g_log) inv_compare(a);   /* exp179 */
    }
}
/* exp156: al reaparecer el juego vuelve a dar el equipo de la mision (metodo +0x104 del personaje,
 * vtabla 0x7197f8 -> 0x56d4b0, desde 0x54c009: vacia el inventario con 0x5195e0 y lo llena). Si el
 * personaje ya tiene anotado lo que llevaba vivo, se vacia igual y se le da exactamente eso. */
/* exp179: al empezar una mision de la misma operacion el personaje espera lo guardado hasta pasar a vivo
 * (g_carryWait). Si la ronda empieza antes (1 -> 5, sin pasar por vivo), reaparecia aqui sin nada anotado: recibia el
 * equipo de la mision y, al pasar a vivo, tambien lo guardado (el fusil duplicado, 42). Ahora se da lo guardado
 * aqui mismo, una sola vez, y el equipo de la mision solo si no hay nada guardado. */
static void __fastcall resp_loadout(void *actor)
{
    int k = actor ? resp_slot(actor, 0) : -1, i, wait = -1, slot;
    BYTE *ws = actor && !IsBadReadPtr((BYTE *)actor + 0x1e8, 4) ? *(BYTE **)((BYTE *)actor + 0x1e8) : NULL;
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && ws && !IsBadReadPtr(ws, 0xf0)) {
        const CarryInv *src = NULL;
        const char *why = "";
        CarryInv c;
        slot = *(int *)((BYTE *)actor + 8);
        if (slot < 0 || slot >= 4) slot = -1;
        for (i = 0; i < 8; i++) if (g_carryWait[i] == actor) { wait = i; g_carryWait[i] = NULL; }
        if (wait >= 0 && slot >= 0 && g_carry.p[slot].valid) {
            src = &g_carry.p[slot]; why = "con lo guardado de la mision anterior, sin el equipo de la mision (la ronda empezo antes de darselo)";
        } else if (k >= 0 && g_respInv[k].inv.valid) {
            src = &g_respInv[k].inv; why = "con lo que llevaba (no con el equipo de la mision)";
        } else if (g_lvlStartOk && slot >= 0 && g_lvlStart[slot].valid) {
            src = &g_lvlStart[slot]; why = "con lo guardado de la mision anterior (murio antes de anotar lo que llevaba)";
        }
        if (src) {
            c = *src;
            ((void (__fastcall *)(void *))0x5195e0)(ws);
            carry_give(actor, &c);
            k = resp_slot(actor, 1);
            if (k >= 0) { g_respInv[k].inv = c; g_respInv[k].restoreAt = 0; }
            logf_("equipo: personaje %p reaparecio %s", actor, why);
            return;
        }
        logf_("equipo: personaje %p reaparecio sin nada guardado: equipo de la mision", actor);
    }
    ((void (__fastcall *)(void *))0x56d4b0)(actor);
}
/* al pasar a vivo: dar lo guardado (o, si ese jugador no tenia nada guardado, el equipo de la mision) */
static void carry_on_alive(void *actor)
{
    int i, slot;
    for (i = 0; i < 8; i++) if (g_carryWait[i] == actor) break;
    if (i == 8) return;
    g_carryWait[i] = NULL;
    slot = *(int *)((BYTE *)actor + 8);
    if (slot >= 0 && slot < 4 && g_carry.p[slot].valid) carry_give(actor, &g_carry.p[slot]);
    else {
        logf_("equipo: jugador %d sin equipo guardado: equipo de la mision", slot);
        ((void (__fastcall *)(void *))0x56d4b0)(actor);
    }
}
/* exp150: personajes que el coop paso a "muriendo" al inicio de ronda. En el servidor, el muerto
 * (estado 4, 0x56f1b0) solo reaparece si lleva mas de 1 s muerto y su orden trae el disparo
 * (bit 0 -> +0x23c): el "Click and hold LMB to respawn". A estos se les da el disparo solo. */
static struct { void *actor; DWORD t; } g_autoResp[8];
static void auto_resp_mark(void *a)
{
    int i, k = 0;
    for (i = 0; i < 8; i++) if (g_autoResp[i].actor == a || !g_autoResp[i].actor) { k = i; break; }
    g_autoResp[k].actor = a; g_autoResp[k].t = GetTickCount();
}
static int auto_resp_find(void *a)
{
    int i;
    for (i = 0; i < 8; i++)
        if (g_autoResp[i].actor == a) {
            if (GetTickCount() - g_autoResp[i].t > 30000) { g_autoResp[i].actor = NULL; return -1; }
            return i;
        }
    return -1;
}
static int auto_resp_on(void *a)
{
    return g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && a && auto_resp_find(a) >= 0 &&
           !IsBadReadPtr((BYTE *)a + 0x2e0, 4);
}
static void __fastcall srv_dead_upd(void *self)
{
    static DWORD lastLog;
    int on = auto_resp_on(self);
    if (on) *((BYTE *)self + 0x23c) = 1;
    ((void (__fastcall *)(void *))0x56f1b0)(self);
    /* exp152: diagnostico de las condiciones de 0x56f1b0 (disparo, tiempo muerto, jugador, sitio libre) */
    if (on && g_log && GetTickCount() - lastLog > 500) {
        BYTE *a = (BYTE *)self;
        lastLog = GetTickCount();
        logf_("reaparicion automatica: personaje %p estado %d, disparo %d, muerto %.2f s, red %d, jugador %d, sitio %d",
              self, *(int *)(a + 0x2e0), a[0x23c], *(float *)(a + 0x2d0),
              ((char (__cdecl *)(void))0x616180)() != 0,
              ((char (__cdecl *)(DWORD))0x60d6f0)(*(DWORD *)(a + 8)) != 0,
              ((char (__cdecl *)(void *))0x61ccd0)(self) != 0);
    }
}
/* exp153: en el servidor el personaje no pasa de "muriendo" (3, 0x56f050): reaparece de ahi con el
 * disparo (+0x23c) pasado 1 s, o solo a los 15 s (0x70d03c). Tambien se le da el disparo. */
static void __fastcall srv_dying_upd(void *self)
{
    static DWORD lastLog;
    int on = auto_resp_on(self);
    if (on) *((BYTE *)self + 0x23c) = 1;
    ((void (__fastcall *)(void *))0x56f050)(self);
    if (on && g_log && GetTickCount() - lastLog > 500) {
        BYTE *a = (BYTE *)self;
        lastLog = GetTickCount();
        logf_("reaparicion automatica (muriendo): personaje %p estado %d, disparo %d, %.2f s", self,
              *(int *)(a + 0x2e0), a[0x23c], *(float *)(a + 0x2d0));
    }
}
/* exp152: la orden del jugador (0x56e420, desde 0x570ae8 y 0x571345) vuelve a poner +0x23c con su
 * bit 0 en cada orden: a los marcados se les pone el disparo en la orden misma mientras estan muertos */
static void __fastcall srv_apply_dead(void *self, void *unused, BYTE *cmd)
{
    if (cmd && auto_resp_on(self) && *(int *)((BYTE *)self + 0x2e0) >= 3 && !IsBadWritePtr(cmd + 0x0c, 4))
        *(DWORD *)(cmd + 0x0c) |= 1;
    ((void (__fastcall *)(void *, void *, BYTE *))0x56e420)(self, unused, cmd);
}
static void __fastcall hkAState(void *self, void *unused, int st)
{
    int before = self && !IsBadReadPtr((BYTE *)self + 0x2e0, 4) ? *(int *)((BYTE *)self + 0x2e0) : -1;
    int orig = st;
    static int busy;
    g_lastActor = self;
    note_player_actor(self);
    /* exp132: la reaparicion no pasa por aqui; se usa el inicio de ronda (5 estando vivo, tras el Ready) + 4 s.
     * exp136: cada jugador hace su inicio de ronda al pulsar Ready y esa "muerte" corta el sonido de la
     * intro: se vuelve a programar con cada uno (hasta 4 veces), asi vale el del ultimo en pulsar Ready */
    if (st == 5 && before == 2 && g_intro.dst && g_intro.p2 && g_intro.resent < 4 && GetTickCount() - g_intro.t < 120000 &&
        g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        g_intro.resent++;
        g_intro.at = GetTickCount() + 4000;
        logf_("intro: inicio de ronda con el otro jugador; se relanzara en 4 s");
    }
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && !busy) {
        if (st == 1) st = 2;
        /* al empezar la ronda el servidor manda a todos a "esperando reaparecer" (5); en coop un
         * jugador que ya esta vivo no debe pasar por la reaparicion (queda congelado) */
        /* al empezar la ronda el servidor manda a todos a "esperando reaparecer" (5) estando vivos;
         * asi quedan congelados. Solo el ciclo muerte -> reaparicion los deja bien, como cuando un
         * enemigo los mata: se pasa antes por "muerto" (4) */
        else if (st == 5 && before == 2) {
            st = 3;   /* "muriendo": el juego sigue solo (muerto, espera, reaparicion), como una muerte real */
            auto_resp_mark(self);   /* exp150: y reaparece sin clic */
            logf_("servidor: personaje %p pasa a muriendo (inicio de ronda)", self);
        }
        else if (0 && st == 5 && oSpawn) {
            /* reaparicion: las misiones no tienen puntos multijugador; colocar en los puntos de
             * inicio de la mision (0x61d7c0 tiene esa alternativa) y dejarlo vivo */
            char ok;
            busy = 1;
            ok = oSpawn(self, 1);
            busy = 0;
            logf_("servidor: personaje %p colocado en el inicio de la mision (%d)", self, ok);
            if (ok) st = 2;
        }
        /* +0x2b8 = "reaparicion pendiente": lo pone la creacion del personaje y solo lo quita la
         * rutina de reaparicion multijugador (0x56f270), que en misiones no encuentra puntos */
        if (st == 2 && !IsBadWritePtr((BYTE *)self + 0x2b8, 1)) *((BYTE *)self + 0x2b8) = 0;
        if (st == 2) carry_on_alive(self);   /* exp154 */
        if (st == 2 && before >= 3 && before <= 5) {   /* exp155: reaparicion */
            int k = resp_slot(self, 0);
            if (k >= 0 && g_respInv[k].inv.valid) g_respInv[k].restoreAt = GetTickCount() + 500;
        }
        if (st == 2) {
            int k = auto_resp_find(self);
            if (k >= 0) {
                logf_("servidor: personaje %p reaparecio solo tras el inicio de ronda (%lu ms)", self, GetTickCount() - g_autoResp[k].t);
                g_autoResp[k].actor = NULL;
            }
        }
    }
    if (g_log && before != st)
        logf_("servidor: estado del personaje %p: %d -> %d%s [desde %p]", self, before, st,
              orig != st ? " (vivo en vez de espectador)" : "", __builtin_return_address(0));
    oAState(self, unused, st);
}

/* 0x61d570 elige el punto de aparicion: en partidas en red (0x60d650) busca puntos de
 * multijugador, que las misiones de campana no tienen (el jugador acaba fuera del mapa).
 * En coop en red esa llamada (0x61d57f) responde "no es en red" y se usa el inicio de la mision. */
typedef char (__cdecl *PFN_ISNET)(void);
/* 0x512460 = tiempo de reaparicion de un objeto (tipo, numero de jugadores), lo usa solo la
 * cuenta atras de los objetos recogibles (0x57cf23). En coop en red se escala con TiempoReaparicion. */
static float __cdecl item_resp_time(int type, int players)
{
    float t = ((float (__cdecl *)(int, int))0x512460)(type, players);
    static int logged[64];
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        float nt = t * (float)g_itemRespawnPct / 100.0f;
        if (type >= 0 && type < 64 && !logged[type]) {
            logged[type] = 1;
            logf_("objeto tipo %d: reaparece a los %.0f s (original %.0f s, %d jugadores)", type, nt, t, players);
        }
        return nt;
    }
    return t;
}
static char __cdecl spawn_isnet(void)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) return 0;
    return ((PFN_ISNET)0x60d650)();
}
/* exp180: pared invisible de level04b (Evitar los refuerzos). No es un muro del coop ni un objeto: son 3 poligonos de
 * la malla fija del nivel, una V de norte a sur que sale de (-129.3, -82.6), y dejan los tanques al otro lado; en
 * PC no hay otra forma de destruirlos (en PS2 ahi salia un panzerschreck).
 * Malla del nivel: 0x768a94 -> 0x768aa0 piezas de 0x28 bytes (+0 malla, +0x1c desplazamiento XYZ). Malla (vtabla
 * 0x6ed76c): +0x24 vertices, +0x28 XYZ, +0x2c poligonos, +0x30 4 indices WORD cada uno (0xffff = triangulo), +0x34 una
 * WORD de marcas por poligono. 0x62dc30 junta los poligonos con los que se choca: marca 0x200 = solo frena a
 * los jugadores (los NPC llevan 0x1000 en su nodo y la cruzan); marca 0x20 = nadie choca. Se pone la 0x20 solo a los
 * de marca 0x200 que caen enteros en esa zona. Lo hace cada PC en su copia del nivel, solo en el coop en red. */
static void wall04b_tick(void)
{
    static DWORD last;
    const char *nm = mission_name(*(long *)0x757530);
    BYTE *e;
    DWORD ne, i, k;
    int done = 0;
    if (GetTickCount() - last < 2000) return;
    last = GetTickCount();
    if (!nm || _strnicmp(nm, "level04b", 8)) return;
    e = *(BYTE **)0x768a94; ne = *(DWORD *)0x768aa0;
    if (!e || !ne || ne > 4096 || IsBadReadPtr(e, ne * 0x28)) return;
    for (i = 0; i < ne; i++, e += 0x28) {
        BYTE *m = *(BYTE **)e;
        float *off = (float *)(e + 0x1c), *v;
        DWORD nv, np;
        WORD *ix, *fl;
        if (!m || IsBadReadPtr(m, 0x38) || *(DWORD *)m != 0x6ed76c) continue;
        nv = *(DWORD *)(m + 0x24); v = *(float **)(m + 0x28); np = *(DWORD *)(m + 0x2c);
        ix = *(WORD **)(m + 0x30); fl = *(WORD **)(m + 0x34);
        if (!v || !ix || !fl || nv > 0xffff || np > 0xffff || IsBadReadPtr(v, nv * 12) || IsBadReadPtr(ix, np * 8) || IsBadWritePtr(fl, np * 2)) continue;
        for (k = 0; k < np; k++) {
            int j, in = 1;
            if ((fl[k] & 0x220) != 0x200) continue;
            for (j = 0; j < 4 && in; j++) {
                float x, z;
                WORD q = ix[k * 4 + j];
                if (q == 0xffff) continue;
                if (q >= nv) { in = 0; break; }
                x = v[q * 3] + off[0]; z = v[q * 3 + 2] + off[2];
                in = x > -141.f && x < -128.f && z > -84.f && z < -55.f;
            }
            if (!in) continue;
            fl[k] |= 0x20;
            done++;
        }
    }
    if (done) logf_("level04b: pared invisible de los tanques quitada (%d poligonos)", done);
}
/* exp144: reloj de la brujula (manecillas HH:MM:SS). El HUD (0x505016) pide la hora a 0x607ba0: en red
 * devuelve lo que le queda a la ronda (0 sin limite de tiempo: las tres manecillas en las 12); en la
 * campana, el tiempo de mision (0x7e2e50 = reloj 0x76833c - inicio 0x7e2e54). Solo en el coop en red,
 * y solo para el HUD: los otros que usan 0x607ba0 (0x608951, 0x610213) siguen igual.
 * exp148: en la campana cada mision empieza a una hora propia (llega unos segundos despues de cargar,
 * con los mensajes de tiempo del servidor 0x8030-0x8032; en red no llega). Se suma la hora medida en la
 * campana (exp147, tabla en PENDIENTES-ONLINE.md) segun la mision actual (0x757530). */
static const struct { const char *lvl; float t; } g_levelTod[] = {
    {"level01a", 0.f},     {"level02b", 26241.3f}, {"level02d", 41180.9f}, {"level02e", 21613.2f},
    {"level03a", 43927.4f}, {"level03b", 46163.7f}, {"level03c", 49363.8f}, {"level03d", 58799.1f},
    {"level03e", 60016.7f}, {"level01b", 7988.9f},  {"level04a", 38062.1f}, {"level04b", 54191.0f},
    {"level04c", 7481.1f},  {"level05a", 48967.2f}, {"level05b", 52067.3f}, {"level05c", 54380.8f},
    {"level05d", 55814.6f}, {"level05e", 65583.4f}, {"level05f", 68106.5f}, {"level06a", 3598.0f},
    {"level06b", 51294.1f}, {"level06c", 53090.1f}, {"level06d", 57815.3f}, {"level06e", 72872.4f},
    {"level08a", 62500.7f}, {"level08b", 65551.9f}, {"level08d", 69919.4f}, {"level02a", 23740.8f},
};
static float level_tod(void)
{
    long cur = *(long *)0x757530;
    const char *nm;
    int i;
    if (cur < 0 || cur >= 64) return 0.f;
    nm = *(const char **)(0x757538 + cur * 40);
    if (!nm || IsBadReadPtr(nm, 4)) return 0.f;
    for (i = 0; i < (int)(sizeof g_levelTod / sizeof g_levelTod[0]); i++)
        if (!_stricmp(nm, g_levelTod[i].lvl)) return g_levelTod[i].t;
    return 0.f;
}
static float __cdecl hud_clock_time(void)
{
    static DWORD lastLog;
    float t;
    int net = g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
    if (net) {
        t = *(float *)0x7e2e50;
        if (t < 0.f) t = 0.f;
        t += level_tod();
    } else t = ((float (__cdecl *)(void))0x607ba0)();
    if (g_log && GetTickCount() - lastLog > 30000) {
        lastLog = GetTickCount();
        logf_("reloj: modo %lu, mision %ld, hora %.1f s = %02d:%02d:%02d", *(DWORD *)ADDR_MODE_CURRENT,
              *(long *)0x757530, t, (int)t / 3600 % 24, (int)t / 60 % 60, (int)t % 60);
    }
    return t;
}
/* exp148: en red el reloj parpadea si a la ronda le quedan menos de 30 s (0x50504e: limite de tiempo
 * 0x60dca0 y partida en red -> bandera +0x98 del reloj). Solo visual; en el coop en red, como en la campana. */
static char __cdecl clock_blink_isnet(void)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) return 0;
    return ((char (__cdecl *)(void))0x60d650)();
}
static void patch_call_to(DWORD at, DWORD expect, void *fn)
{
    BYTE *p = (BYTE *)at;
    DWORD old;
    if (IsBadReadPtr(p, 5) || p[0] != 0xE8 || (DWORD)(p + 5) + *(DWORD *)(p + 1) != expect) {
        logf_("ERROR: llamada inesperada en %08lx", at);
        return;
    }
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)(p + 1) = (DWORD)fn - (DWORD)(p + 5);
    VirtualProtect(p, 5, old, &old);
}

/* exp171: camara de bala en el coop en red. El juego ya la trae hecha para red (entidad de servidor 0x8038,
 * mensaje 0x14 a todos los clientes, entidad de cliente 0x7d841c que pone el tiempo 0x768348 en 0), pero
 * 0x524588 la corta con "es partida en red". Solo decide el servidor: el ajuste CamaraBala del anfitrion
 * vale para todos. En red el juego no tiene el perfil del jugador (0x7e2e58 -> -1) y preguntaria por la
 * opcion del menu: en el coop en red manda solo CamaraBala. Estudio completo: PENDIENTES-ONLINE.md, 7. */
static int coop_net_now(void) { return g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET; }
static char __cdecl bala_isnet(void)
{
    if (coop_net_now()) return !(g_bulletCam && *(BYTE *)0x804a14);
    return ((PFN_ISNET)0x60d650)();
}
static BYTE g_balaProf[0x1000];   /* perfil de mentira: solo se lee +0xfbb (opcion de camara de bala) */
static BYTE *__cdecl bala_profile(int slot)
{
    if (coop_net_now()) { g_balaProf[0xfbb] = 1; return g_balaProf; }
    return ((BYTE *(__cdecl *)(int))0x613000)(slot);
}
static char __fastcall bala_option(void *self, void *unused)
{
    if (coop_net_now()) return 1;
    return ((char (__fastcall *)(void *, void *))0x60d220)(self, unused);
}
/* 0x5ebe80: nota del tiro en el marcador del tirador (+0xc = GUID); "si" = tiro especial, con camara */
static char __fastcall bala_score(void *self, void *unused, DWORD cause, DWORD target, DWORD a3, DWORD a4, DWORD a5, DWORD a6)
{
    char r = ((char (__fastcall *)(void *, void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))0x5ebe80)
             (self, unused, cause, target, a3, a4, a5, a6);
    if (g_log && coop_net_now()) {
        static int n;
        if (n < 300) { n++; logf_("camara de bala: impacto de %lu en %lu (causa %lu): %s", *(DWORD *)((BYTE *)self + 0xc), target, cause & 0xff,
                                  r ? "tiro especial" : "sin camara (no es tiro especial, no murio o esta a menos de 30 m)"); }
    }
    return r;
}
static void __cdecl bala_create(void *fire, DWORD shooter)
{
    ((void (__cdecl *)(void *, DWORD))0x583720)(fire, shooter);
    if (g_log && coop_net_now()) logf_("camara de bala: el servidor la crea, tirador %lu", shooter);
}
/* lado del cliente (tambien en el anfitrion): vtabla 0x71c7e0, +0xc actualizar, +0 destruir. Seguro: el
 * servidor avisa 1 s despues del impacto; si el aviso no llega, la partida quedaria congelada para siempre
 * en ese PC. Pasado el plazo (tiempo real sumado por cuadros) se borra con su propio metodo +4. */
static struct { void *self; float t; int logged, closed; } g_bala;
typedef void (__fastcall *PFN_BALAUPD)(void *, void *);
typedef void *(__fastcall *PFN_BALADTOR)(void *, void *, int);
static void __fastcall hkBalaUpd(BYTE *self, void *unused)
{
    int started;
    float dur, limit;
    if (!coop_net_now()) { ((PFN_BALAUPD)0x580280)(self, unused); return; }
    if (g_bala.self != self) { memset(&g_bala, 0, sizeof g_bala); g_bala.self = self; }
    ((PFN_BALAUPD)0x580280)(self, unused);
    g_bala.t += *(float *)0x76835c;
    started = self[0xb8];
    dur = started ? *(float *)(self + 0xb0) : 0.f;
    if (started && !g_bala.logged) {
        g_bala.logged = 1;
        logf_("camara de bala: empieza (%.0f m, bala %.1f s, trayectoria %ld)", *(float *)(self + 0xac), dur, *(long *)(self + 0x78));
    }
    if (!(dur >= 0.f && dur < 20.f)) dur = 20.f;
    limit = started ? dur + 1.f + 3.f : 3.f;
    if (g_bala.t > limit && !g_bala.closed) {
        g_bala.closed = 1;
        logf_("camara de bala: SEGURO, sigue abierta a los %.1f s (limite %.1f); se cierra aqui", g_bala.t, limit);
        ((PFN_BALAUPD)(*(DWORD **)self)[1])(self, NULL);
    }
}
static void *__fastcall hkBalaDtor(void *self, void *unused, int fl)
{
    float t = g_bala.self == self ? g_bala.t : 0.f;
    int mine = g_bala.self == self;
    void *r = ((PFN_BALADTOR)0x580a10)(self, unused, fl);
    if (mine) {
        memset(&g_bala, 0, sizeof g_bala);
        logf_("camara de bala: termina a los %.1f s, velocidad del tiempo %.2f", t, *(float *)0x768348);
    }
    return r;
}
static void bala_slot(DWORD at, DWORD expect, void *fn)
{
    DWORD old;
    if (IsBadReadPtr((void *)at, 4) || *(DWORD *)at != expect) { logf_("ERROR: vtabla inesperada en %08lx", at); return; }
    VirtualProtect((void *)at, 4, PAGE_READWRITE, &old);
    *(DWORD *)at = (DWORD)fn;
    VirtualProtect((void *)at, 4, old, &old);
}
static void bala_install(void)
{
    /* primero el seguro del cliente; la puerta del servidor, al final */
    bala_slot(0x71c7ec, 0x580280, (void *)hkBalaUpd);
    bala_slot(0x71c7e0, 0x580a10, (void *)hkBalaDtor);
    /* exp173: en red el reloj de la camara arranca en -1,5 s (servidor 0x582e4c, cliente 0x582d90) y solo da
     * problemas: fundido negro y camara sin sitio (azul), y el servidor suelta el impacto en el acto, porque
     * 0x5833c0 pide 0x582c70(distancia recorrida) y una distancia negativa significa "soltar todo": el enemigo
     * moria antes de que saliera la bala. Arranca en 0, como en la campana, en los dos lados. */
    patch_call_to(0x582e4c, 0x60d650, (void *)spawn_isnet);
    patch_call_to(0x582d90, 0x60d650, (void *)spawn_isnet);
    patch_call_to(0x524578, 0x5ebe80, (void *)bala_score);
    patch_call_to(0x51b8a1, 0x583720, (void *)bala_create);
    patch_call_to(0x5245c2, 0x613000, (void *)bala_profile);
    patch_call_to(0x52463b, 0x60d220, (void *)bala_option);
    patch_call_to(0x524647, 0x60d220, (void *)bala_option);
    patch_call_to(0x524588, 0x60d650, (void *)bala_isnet);
    logf_("online: camara de bala %s (cuenta la del anfitrion)", g_bulletCam ? "ACTIVADA" : "desactivada");
}

/* exp175: trucos en el coop en red. Quien consulta cada uno:
 * - Panzer: 0x51b687, el servidor al recibir un tiro de rifle con mira de cualquier jugador (crea la explosion).
 * - Stealth: 0x5279d6, ruido que oyen los NPC (servidor); 0x516d09, "arma silenciosa"; 0x52a622, sonido del
 *   disparo (en cada PC).
 * - Reb00: 0x4f8860 arma el menu de pausa cada vez que se abre y en red se salta la pagina 0x58; las
 *   casillas (jugador local +0x74) van al servidor con el mensaje 0x800d (0x562790) y alli 0x56c4b0 las pone en
 *   el personaje (+0x238) solo si no es partida en red (0x56c4b3). */
static int cheat_bits(void)
{
    BYTE v = *(BYTE *)0x7e33c1;
    return coop_net_now() && (v & 0xf0) == 0xa0 ? v & 0xf : 0;
}
static char __cdecl cheat_panzer(void)
{
    if (cheat_bits() & CHEAT_PANZER) return 1;
    return ((PFN_ISNET)0x60d8b0)();
}
static char __cdecl cheat_stealth(void)
{
    if (cheat_bits() & CHEAT_STEALTH) return 1;
    return ((PFN_ISNET)0x60d990)();
}
static int g_rebClear;   /* 1 mientras se le quitan las casillas a un personaje */
static char __cdecl cheat_reb_isnet(void)
{
    if (g_rebClear || (cheat_bits() & CHEAT_REB00)) return 0;
    return ((PFN_ISNET)0x60d650)();
}
/* el servidor recibe las casillas de un jugador (vtabla del personaje 0x7197f8 +0x134) */
static void __fastcall hkRebMsg(BYTE *ch, void *unused, DWORD bits)
{
    static struct { DWORD guid, bits; } seen[8];
    int i, f = -1;
    if (g_log && coop_net_now() && ch && !IsBadReadPtr(ch, 0x23c)) {
        DWORD guid = *(DWORD *)(ch + 4 + *(int *)(*(BYTE **)(ch + 4) + 4) + 4);
        for (i = 0; i < 8 && seen[i].guid != guid; i++) if (!seen[i].guid && f < 0) f = i;
        if (i == 8 && f >= 0) { i = f; seen[i].guid = guid; seen[i].bits = 0; }
        if (i < 8 && seen[i].bits != bits) {
            seen[i].bits = bits;
            logf_("trucos: jugador %lu -> dios %lu, silencio %lu, invisible %lu, municion %lu, proyectiles %lu%s", guid, bits & 1, bits >> 1 & 1,
                  bits >> 2 & 1, bits >> 3 & 1, bits >> 4 & 1, cheat_bits() & CHEAT_REB00 ? "" : " (NO permitido: Reb00=0)");
        }
    }
    ((void (__fastcall *)(BYTE *, void *, DWORD))0x56c4b0)(ch, unused, bits);
}
/* exp176: modo dios. 0x56c4b0 quita al personaje la marca "se le puede danar" (bit 0 de +0xc), pero en red
 * 0x56d7f0 (proteccion al aparecer, contador +0x260; llamada en 0x56ecb0) la vuelve a poner en cada cuadro en
 * cuanto acaba el contador. Despues de el se quita otra vez a quien tenga puesto el modo dios. */
static void __fastcall hkSpawnProt(BYTE *ch, void *unused)
{
    ((void (__fastcall *)(BYTE *, void *))0x56d7f0)(ch, unused);
    if (*(DWORD *)(ch + 0x238) && coop_net_now() && !(cheat_bits() & CHEAT_REB00)) {   /* el anfitrion apago Reb00 */
        g_rebClear = 1;
        hkRebMsg(ch, NULL, 0);
        g_rebClear = 0;
    }
    if ((cheat_bits() & CHEAT_REB00) && (*(DWORD *)(ch + 0x238) & 1))
        *(DWORD *)(ch + *(int *)(*(BYTE **)(ch + 4) + 8) + 0xc) &= ~1u;
}
/* exp177: cambios en mitad de la partida. Si cambia lo que quiere el anfitrion, se apunta en las reglas en uso y en las
 * pendientes (0x7e3960) y se reenvian a todos con el mismo mensaje de cada ronda (0x613730(8, 0x8032, 1) ->
 * SetGameMode en los demas PC). Asi se enteran los demas jugadores: el sonido de Stealth y la pagina de Reb00
 * dependen de su propio PC. */
static void cheats_tick(void)
{
    static DWORD last;
    static int ffLast = -2;
    float *ffNow = (float *)(0x7e33b4 + 0xe4), *ffNext = (float *)(0x7e3960 + 0x9c + 0xe4), ff;
    int want, ini = g_ffIni, cheats = 0, fire = 0;
    if (GetTickCount() - last < 250 || !coop_net_now() || !*(BYTE *)0x804a14 || !*(BYTE *)0x7e3311) return;
    last = GetTickCount();
    want = cheats_want();
    if (want != cheat_bits()) {
        *(BYTE *)0x7e33c1 = *(BYTE *)(0x7e3960 + 0x9c + 0xd) = (BYTE)(want ? 0xa0 | want : 0);
        cheats = 1;
    }
    /* exp178: fuego amigo, si cambia en el ini o si la consulta del juego contesta otra cosa en el PC del anfitrion */
    if (ini >= 0 && ffLast != -2 && ini != ffLast && *ffNow != (float)ini) { *ffNow = *ffNext = (float)ini; fire = 1; }
    ffLast = ini;
    ff = ((float (__cdecl *)(void))0x60ea70)();
    if (ff >= 0.f && ff <= 1.f && ff != *ffNow) { *ffNow = *ffNext = ff; fire = 1; }
    if (!cheats && !fire) return;
    ((char (__cdecl *)(int, int, int))0x613730)(8, 0x8032, 1);
    if (cheats) cheats_log("cambio en vivo, enviado a todos", (const BYTE *)0x7e33b4);
    if (fire) logf_("fuego amigo: %.0f %% (cambio en vivo, enviado a todos)", *ffNow * 100.f);
}
/* al reaparecer o cambiar de mision el servidor crea otro personaje sin trucos: mientras haya alguna casilla
 * puesta se le repite el mensaje cada 2 s (0x56c4b0 solo vuelve a poner lo mismo) */
static void reb_tick(void)
{
    static DWORD last;
    BYTE *p;
    if (GetTickCount() - last < 2000 || !(cheat_bits() & CHEAT_REB00)) return;
    last = GetTickCount();
    p = ((BYTE *(__cdecl *)(int))0x4a1660)(0);
    if (!p || IsBadReadPtr(p, 0x78) || !(*(DWORD *)(p + 0x74) & 0x1f) || *(DWORD *)(p + 4) == 999) return;
    ((void (__fastcall *)(void *, void *))0x562790)(p, NULL);
}
/* menu de pausa: 0x4f8bcf es donde se juntan los dos caminos, antes del ultimo boton (salir). En la campana,
 * 0x4f8b91 anade justo antes el boton de la pagina 0x58 y vuelve a 0x4f8bcf; en red se hace pasar por ahi una vez */
static DWORD g_rebDone __attribute__((used)), g_rebAdd __attribute__((used)) = 0x4f8b91;
static DWORD g_rebBack __attribute__((used)) = 0x4f8bd6, g_rebFn __attribute__((used)) = 0x4d5ff0;
__attribute__((used)) static int __cdecl reb_menu_want(void)
{
    int on = (cheat_bits() & CHEAT_REB00) != 0;
    if (g_online) logf_("menu de pausa armado (modo %lu): pagina de trucos %s", *(DWORD *)ADDR_MODE_CURRENT, on ? "SI" : "no");
    return on;
}
void hkRebMenu(void);
__asm__(".text\n_hkRebMenu:\n"
        "\tcmpl $0, _g_rebDone\n\tjne 1f\n"
        "\tpushal\n\tcall _reb_menu_want\n\ttestl %eax, %eax\n\tpopal\n\tje 2f\n"
        "\tmovl $1, _g_rebDone\n\tjmp *_g_rebAdd\n"
        "1:\tmovl $0, _g_rebDone\n"
        "2:\tpushl $0x47\n\tcall *_g_rebFn\n\tjmp *_g_rebBack\n");
static void cheats_install(void)
{
    static const BYTE eM[] = {0x6a, 0x47, 0xe8, 0x1a, 0xd4, 0xfd, 0xff};
    BYTE *m = (BYTE *)0x4f8bcf;
    DWORD old;
    patch_call_to(0x51b687, 0x60d8b0, (void *)cheat_panzer);
    patch_call_to(0x516d09, 0x60d990, (void *)cheat_stealth);
    patch_call_to(0x5279d6, 0x60d990, (void *)cheat_stealth);
    patch_call_to(0x52a622, 0x60d990, (void *)cheat_stealth);
    patch_call_to(0x56c4b3, 0x60d650, (void *)cheat_reb_isnet);
    bala_slot(0x71992c, 0x56c4b0, (void *)hkRebMsg);
    patch_call_to(0x56ecb0, 0x56d7f0, (void *)hkSpawnProt);   /* exp176 */
    if (IsBadReadPtr(m, 7) || memcmp(m, eM, 7)) { logf_("ERROR: menu de pausa inesperado en 004f8bcf"); return; }
    VirtualProtect(m, 7, PAGE_EXECUTE_READWRITE, &old);
    m[0] = 0xe9; *(DWORD *)(m + 1) = (DWORD)hkRebMenu - (DWORD)(m + 5); m[5] = m[6] = 0x90;
    VirtualProtect(m, 7, old, &old);
}

/* exp159 (diagnostico, Log=1): acciones del jugador (0x5e8972 -> 0x5e8130). Si lleva a alguien (+0x184 del
 * personaje = GUID del cuerpo), la accion de soltar sale de preguntar al cuerpo: objeto 0x513f40(guid),
 * su metodo +0x9c (proveedor) y el +0x48(0) del proveedor (1 = se puede); luego el estado del portador
 * (0x513f90(personaje->d0 + 0x5c, 2): 9/0xa/0xf/0x1c lo impiden) y +0x18e. Se anota cuando cambia. */
/* exp160: en coop (modos 2 y 4) a los aliados heridos (p. ej. el companero de Karlshorst) se les da el
 * director de herido del coop (vtabla 0x730520, para reanimar) en vez del de cuerpos (0x72fe78). Su metodo
 * +0x48 (0x5faff0) responde 0 cuando el herido vivo ya va cargado, asi que no sale "soltar". El de cuerpos
 * (0x5f8e70) responde 4 (soltar herido). Mientras se arman las acciones del jugador que lo lleva, se
 * responde 4 como en la campana (solo NPC, no jugadores 1000/1001). */
/* exp166 (diagnostico, Log=1): cada explosion de objeto (0x523970, desde 0x526382 y 0x57b8b1) anota las
 * direcciones de retorno de la pila, para ver que provoca que la TNT lanzada estalle al acercarse un jugador. */
static int __cdecl explo_log(DWORD site, void *a, DWORD b, DWORD c)
{
    static int n;
    int r = ((int (__cdecl *)(void *, DWORD, DWORD))0x523970)(a, b, c);
    if (g_log && n < 40) {
        DWORD *sp = (DWORD *)__builtin_frame_address(0), ra[8] = {0}, k = 0, j;
        n++;
        for (j = 1; j < 160 && k < 8 && !IsBadReadPtr(sp + j, 4); j++)
            if (sp[j] > 0x401000 && sp[j] < 0x6b0000 && sp[j] != site + 5) ra[k++] = sp[j];
        logf_("explosion: desde %08lx radio %.1f | pila %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", site, *(float *)&b,
              ra[0], ra[1], ra[2], ra[3], ra[4], ra[5], ra[6], ra[7]);
    }
    return r;
}
/* exp168: la TNT lanzada en red es la mina del multijugador. Su actualizacion (0x555680, estado +0x50)
 * en el estado 2 busca jugadores cerca (0x5543a0, llamada en 0x5556bd); si hay alguno pita (0x553d10) y
 * estalla 1-2 s despues. En la campana no existen minas de proximidad: en coop en red nunca detecta a
 * nadie. Sigue estallando por dano (disparo o explosion), que va por 0x553dc4 sin pasar por aqui. */
static char __fastcall hkMineProx(BYTE *mine, void *u)
{
    static int n;
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        if (g_log && n++ < 3) logf_("mina: deteccion de proximidad desactivada (coop en red)");
        return 0;
    }
    return ((char (__fastcall *)(BYTE *, void *))0x5543a0)(mine, u);
}
static int __cdecl hkExplo1(void *a, DWORD b, DWORD c) { return explo_log(0x526382, a, b, c); }
static int __cdecl hkExplo2(void *a, DWORD b, DWORD c) { return explo_log(0x57b8b1, a, b, c); }
static BYTE *g_actCh;
static volatile LONG g_dropFixed;
typedef DWORD (__fastcall *PFN_PROV48)(BYTE *, void *, int);
static DWORD __fastcall hkCoopCasualty48(BYTE *dir, void *u, int searching)
{
    DWORD r = ((PFN_PROV48)0x5faff0)(dir, u, searching);
    static volatile LONG calls;
    if (g_log && InterlockedIncrement(&calls) <= 5) logf_("soltar: director del coop +48(%d) -> %lu (en acciones %d)", searching, r, g_actCh != NULL);
    if (!r && !searching && g_actCh && dir && !IsBadReadPtr(dir + 8, 4)) {
        BYTE *b = *(BYTE **)(dir + 8);
        if (b && !IsBadReadPtr(b, 0x300) && !IsBadReadPtr(*(BYTE **)(b + 4), 0xc)) {
            BYTE *vb = *(BYTE **)(b + 4);
            DWORD guid = *(DWORD *)(b + *(int *)(vb + 4) + 8);
            float hp = *(float *)(b + *(int *)(vb + 8) + 0x30);
            /* exp161: sin exigir salud > 0 (el herido del coop puede estar a 0); como el director de cuerpos:
             * vivo -> 4 (soltar herido), a 0 -> 2 (soltar cuerpo) */
            if (guid != 1000 && guid != 1001 && *(DWORD *)(g_actCh + 0x184) == guid) {
                r = hp > 0.f ? 4 : 2;
                if (InterlockedIncrement(&g_dropFixed) <= 3) logf_("soltar: herido guid %lu (salud %.2f) con director del coop -> se ofrece soltar (%lu)", guid, hp, r);
            }
        }
    }
    return r;
}
/* exp162 (diagnostico): "hay sitio para soltar" del director de cuerpos (metodo +0x54 = 0x5f9e90) hace dos
 * consultas de espacio 0x632420(punto, forma 0x7e2698 / 0x7e2674, objeto a ignorar = el del portador) en
 * 0x5f9f95 y 0x5f9fef; las dos deben dar distinto de 0. Se anota el resultado cuando cambia. */
typedef char (__cdecl *PFN_SPACEQ)(float *, void *, DWORD);
static char __cdecl hkDropSpace1(float *p, void *shape, DWORD ign)
{
    static int last = -1, n;
    char r = ((PFN_SPACEQ)0x632420)(p, shape, ign);
    if (g_log && (r != last || ++n % 400 == 0) && p && !IsBadReadPtr(p, 12)) {
        last = r;
        logf_("soltar: sitio 1 (forma %p, ignora %08lx) en (%.2f, %.2f, %.2f) -> %d", shape, ign, p[0], p[1], p[2], r);
    }
    return r;
}
/* exp163: id del objeto de colision del cuerpo que lleva el portador de las acciones (para ignorarlo) */
/* exp164: objeto de colision del cuerpo que lleva el portador de las acciones */
static BYTE *carried_col(void)
{
    BYTE *b, *vb, *col;
    DWORD guid;
    if (!g_actCh || IsBadReadPtr(g_actCh + 0x184, 4)) return NULL;
    guid = *(DWORD *)(g_actCh + 0x184);
    if (guid == 0x3e7) return NULL;
    b = ((BYTE *(__cdecl *)(DWORD))0x513f40)(guid);
    if (!b || IsBadReadPtr(b, 8) || IsBadReadPtr(*(BYTE **)(b + 4), 0xc)) return NULL;
    vb = *(BYTE **)(b + 4);
    if (IsBadReadPtr(b + *(int *)(vb + 8) + 0x10, 4)) return NULL;
    col = *(BYTE **)(b + *(int *)(vb + 8) + 0x10);
    return (col && !IsBadReadPtr(col, 0x58)) ? col : NULL;
}
static char __cdecl hkDropSpace2(float *p, void *shape, DWORD ign)
{
    static int last = -1, n, nfix, ndiag;
    char r = ((PFN_SPACEQ)0x632420)(p, shape, ign);
    if (!r) {
        /* exp163/164: en red el cuerpo cargado queda en la posicion del portador y la consulta choca con el.
         * La consulta solo ignora un id, asi que durante la repeticion el cuerpo usa el id del portador
         * (se ignoran los dos) y luego se restaura. */
        BYTE *col = carried_col();
        char rb = 0, r2 = 0;
        if (col) {
            DWORD bid = *(DWORD *)(col + 4);
            rb = ((PFN_SPACEQ)0x632420)(p, shape, bid);
            *(DWORD *)(col + 4) = ign;
            r2 = ((PFN_SPACEQ)0x632420)(p, shape, ign);
            *(DWORD *)(col + 4) = bid;
            if (g_log && ndiag++ < 8)
                logf_("soltar: sitio 2 ocupado | cuerpo col %p id %08lx banderas %08lx | ignorando el cuerpo -> %d | ignorando cuerpo y portador -> %d", col, bid, *(DWORD *)(col + 0x54), rb, r2);
            if (r2) { r = 1; if (g_log && nfix++ < 3) logf_("soltar: lo unico que estorbaba eran portador y cuerpo -> se da por libre"); }
        } else if (g_log && ndiag++ < 8) logf_("soltar: sitio 2 ocupado y no se encontro el cuerpo cargado (portador %p)", g_actCh);
    }
    if (g_log && (r != last || ++n % 400 == 0) && p && !IsBadReadPtr(p, 12)) {
        last = r;
        logf_("soltar: sitio 2 (forma %p, ignora %08lx) en (%.2f, %.2f, %.2f) -> %d", shape, ign, p[0], p[1], p[2], r);
    }
    return r;
}
static void __fastcall hkActions(BYTE *act, void *u)
{
    static DWORD last[6];
    g_actCh = (act && !IsBadReadPtr(act + 0x144, 4)) ? *(BYTE **)(act + 0x144) : NULL;
    if (g_actCh && IsBadReadPtr(g_actCh, 0x300)) g_actCh = NULL;
    ((void (__fastcall *)(BYTE *, void *))0x5e8130)(act, u);
    g_actCh = NULL;
    if (g_log && act && !IsBadReadPtr(act + 0x144, 4)) {
        BYTE *ch = *(BYTE **)(act + 0x144), *obj = NULL, *prov = NULL, *d0;
        DWORD guid, r48 = 0xffff, st = 0xffff, b18e = 0xff;
        if (!ch || IsBadReadPtr(ch, 0x300)) return;
        guid = *(DWORD *)(ch + 0x184);
        if (guid == 0x3e7) { last[0] = 0; return; }
        obj = ((BYTE *(__cdecl *)(DWORD))0x513f40)(guid);
        if (obj && !IsBadReadPtr(obj, 4) && !IsBadReadPtr(*(void **)obj, 0xa0)) {
            prov = ((BYTE *(__fastcall *)(BYTE *, void *))(*(DWORD **)obj)[0x9c / 4])(obj, 0);
            if (prov && !IsBadReadPtr(prov, 4) && !IsBadReadPtr(*(void **)prov, 0x4c))
                r48 = ((DWORD (__fastcall *)(BYTE *, void *, int))(*(DWORD **)prov)[0x48 / 4])(prov, 0, 0);
        }
        d0 = ((BYTE *(__fastcall *)(BYTE *, void *))(*(DWORD **)ch)[0xd0 / 4])(ch, 0);
        if (d0 && !IsBadReadPtr(d0 + 0x5c, 4)) st = ((DWORD (__fastcall *)(BYTE *, void *, int))0x513f90)(d0 + 0x5c, 0, 2);
        b18e = ch[0x18e];
        if (last[0] != guid || last[1] != (DWORD)obj || last[2] != (DWORD)prov || last[3] != r48 || last[4] != st || last[5] != b18e) {
            last[0] = guid; last[1] = (DWORD)obj; last[2] = (DWORD)prov; last[3] = r48; last[4] = st; last[5] = b18e;
            logf_("soltar: lleva guid %lu | cuerpo %p (vt %08lx) proveedor %p (vt %08lx, +48 = %08lx) -> %ld | +26c %08lx +270 %08lx +274 %08lx | estado portador %ld | +18e %u | parche 730520+48 = %08lx | %s",
                  guid, obj, obj ? *(DWORD *)obj : 0, prov, prov ? *(DWORD *)prov : 0, prov ? (*(DWORD **)prov)[0x48 / 4] : 0, (long)r48,
                  obj && !IsBadReadPtr(obj + 0x274, 4) ? *(DWORD *)(obj + 0x26c) : 0, obj && !IsBadReadPtr(obj + 0x274, 4) ? *(DWORD *)(obj + 0x270) : 0,
                  obj && !IsBadReadPtr(obj + 0x274, 4) ? *(DWORD *)(obj + 0x274) : 0, (long)st, b18e, *(DWORD *)(0x730520 + 0x48),
                  (r48 == 1 && st != 9 && st != 0xa && st != 0xf && st != 0x1c && !b18e) ? "deberia salir SOLTAR" : "NO sale soltar");
        }
    }
}

/* 0x617ad0 = "fin de la ronda?" del servidor (limites de tiempo y puntos del multijugador).
 * En coop en red los limites salen a cero y la ronda acaba a los pocos segundos; la mision
 * debe terminar por sus objetivos, como en la campana. */
typedef char (__cdecl *PFN_OVER)(void);
static PFN_OVER oOver;
static char __cdecl hkOver(void)
{
    char r = oOver();
    if (r && g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        static int n;
        if (n++ < 3) logf_("online: fin de ronda por limites ignorado");
        r = 0;
    }
    return r;
}

#define patch_call(at, fn) patch_call_to(at, 0x60d650, fn)

/* 0x60d650 = "es partida en red?" (262 llamadas). En coop en red se responde "no" en toda la logica
 * de juego (mision, IA, objetos, armas...) para que se comporte como la campana, y "si" solo en el
 * codigo de red de verdad (sesion, mensajes, servidor/cliente, jugadores). */
typedef char (__cdecl *PFN_ISNETG)(void);
static PFN_ISNETG oIsNet;
/* F5 (con Log=1): mientras esta activo se cuentan los sitios que preguntan "es partida en red?"
 * (direccion de retorno) y lo que se les responde; al desactivarlo se vuelcan. Sirve para encontrar
 * la comprobacion que cambia el comportamiento de algo (p. ej. la TNT que en red es una mina). */
typedef struct { DWORD ra; LONG n, yes; } NETSITE;
static NETSITE g_netSite[256];
static volatile LONG g_netDiag, g_netOver;
static void netdiag_add(DWORD ra, char r)
{
    int i;
    for (i = 0; i < 256; i++) {
        if (g_netSite[i].ra == ra) break;
        if (!g_netSite[i].ra) { g_netSite[i].ra = ra; break; }
    }
    if (i == 256) { g_netOver++; return; }
    g_netSite[i].n++;
    if (r) g_netSite[i].yes++;
}
static char __cdecl hkIsNet(void)
{
    DWORD ra = (DWORD)__builtin_return_address(0);
    char r = oIsNet();
    if (r && g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && g_onlineCampaignLogic) {
        /* solo jugabilidad: HUD, inventario, armas, danos, humanos, objetos, disparadores, IA,
         * acciones; mas el reloj de la mision. El flujo de partida (menus, briefing, mision,
         * puntuacion), los jugadores y la red siguen como partida en red. */
        int camp = (ra >= 0x500000 && ra < 0x55c000) ||
                   (ra >= 0x572000 && ra < 0x59d000) ||
                   (ra >= 0x5a2000 && ra < 0x5ed000) ||
                   ra == 0x4a6fed;
        if (camp) r = 0;
    }
    if (g_netDiag) netdiag_add(ra, r);
    return r;
}
/* exp89: mientras F5 esta activo tambien se cuentan los mensajes entre entidades que se envian
 * (0x453ef0(msg, a, b); msg+0 clase de destino, +4 destino (GUID), +0x10 tipo, +0x18 datos) */
typedef struct { DWORD ra, type, kind, dst, d0, d1; LONG n; } MSGSITE;
static MSGSITE g_msgSite[512];
static volatile LONG g_msgOver;
typedef void (__cdecl *PFN_MSGSEND)(BYTE *, int, int);
static PFN_MSGSEND oMsgSend;
static void msgsend_body(BYTE *m, int a, int b)
{
    if (g_log && m && !IsBadReadPtr(m, 0x1c)) {
        DWORD ra = (DWORD)__builtin_return_address(0), type = *(WORD *)(m + 0x10), kind = *(DWORD *)m, dst = *(DWORD *)(m + 4);
        BYTE *dp = *(BYTE **)(m + 0x18);
        /* exp167: orden "tipo 2" a entidades creadas al vuelo (ids 0x30000+, p. ej. la TNT lanzada): quien la
         * manda (pila) y que clase de entidad la recibe (vtabla y la del remitente) */
        if (type == 2 && dst >= 0x30000 && dst < 0x40000) {
            static int n2;
            if (n2 < 40) {
                DWORD *sp = (DWORD *)__builtin_frame_address(0), r[10] = {0}, k = 0, j;
                BYTE *to = ((BYTE *(__cdecl *)(DWORD))0x513f40)(dst);
                n2++;
                for (j = 1; j < 200 && k < 10 && !IsBadReadPtr(sp + j, 4); j++) if (sp[j] > 0x401000 && sp[j] < 0x6b0000) r[k++] = sp[j];
                logf_("orden tipo 2: origen %08lx -> %08lx (vtabla %08lx) | pila %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx",
                      kind, dst, to && !IsBadReadPtr(to, 4) ? *(DWORD *)to : 0, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9]);
            }
        }
        int i;
        /* exp96: mensaje 0x14 = estado de objetivo (Snipe_ServerEntity_Event_Game 0x59a960 -> marcador
         * de la lista de objetivos 0x580ac0): datos +0 posicion, +0xc GUID, +0x10 tipo | banderas */
        if (type == 0x14) {
            static int n14;
            if (n14 < 80) {
                DWORD *sp = (DWORD *)__builtin_frame_address(0), r[4] = {0}, k = 0, j;
                n14++;
                for (j = 1; j < 64 && k < 4 && !IsBadReadPtr(sp + j, 4); j++) if (sp[j] > 0x401000 && sp[j] < 0x6b0000) r[k++] = sp[j];
                if (dp && !IsBadReadPtr(dp, 0x14))
                    logf_("objetivo msg 0x14 [modo %lu]: %08lx -> %08lx datos guid %08lx tipo %lu banderas %lx pos (%.1f, %.1f, %.1f) | pila %08lx %08lx %08lx %08lx",
                          *(DWORD *)ADDR_MODE_CURRENT, kind, dst, *(DWORD *)(dp + 0xc), *(DWORD *)(dp + 0x10) & 0x1fffffff, *(DWORD *)(dp + 0x10) >> 29,
                          *(float *)dp, *(float *)(dp + 4), *(float *)(dp + 8), r[0], r[1], r[2], r[3]);
                else logf_("objetivo msg 0x14 [modo %lu]: %08lx -> %08lx sin datos (%p)", *(DWORD *)ADDR_MODE_CURRENT, kind, dst, dp);
            }
        }
        /* exp122: cinematicas. El controlador del servidor (Asura_ServerEntity_CutsceneController,
         * 0x45a380...) manda al del cliente (clase 2) 0x20 = empezar / 0x21 = empezar en t;
         * datos +0 indice de cinematica, +4 tiempo */
        if (kind == 2 && type >= 0x20 && type <= 0x24) {
            static int nc;
            if (nc < 100) {
                nc++;
                logf_("cinematica enviada [modo %lu]: msg %02lx -> %08lx indice %d t %.2f (envio %d %d, desde %08lx)", *(DWORD *)ADDR_MODE_CURRENT, type, dst,
                      dp && !IsBadReadPtr(dp, 8) ? *(WORD *)dp : -1, dp && !IsBadReadPtr(dp, 8) && type == 0x21 ? *(float *)(dp + 4) : 0.f, a, b, ra);
            }
        }
        /* ruido: actualizaciones de red de cada cuadro (exp89) */
        if (ra == 0x455f41 || ra == 0x599dfc || ra == 0x454765 || ra == 0x59eabc || ra == 0x5e4edc || ra == 0x6137a9 || ra == 0x44e17e) {
            oMsgSend(m, a, b);
            return;
        }
        /* exp91: linea de tiempo de la mision: cada combinacion (tipo, origen, destino, sitio) de los
         * mensajes de disparadores y metas (tipos < 0x100 y 0x8001-0x8004) se anota las primeras 3 veces */
        if (g_log && (type < 0x100 || (type >= 0x8001 && type <= 0x8004))) {
            static struct { DWORD ra, type, src, dst; int n; } seen[4096];
            static int nseen, full;
            int q;
            for (q = 0; q < nseen; q++) if (seen[q].ra == ra && seen[q].type == type && seen[q].src == kind && seen[q].dst == dst) break;
            if (q == nseen && nseen < 4096) { seen[q].ra = ra; seen[q].type = type; seen[q].src = kind; seen[q].dst = dst; seen[q].n = 0; nseen++; }
            if (q < nseen && seen[q].n < 3) {
                seen[q].n++;
                logf_("cadena [%lu ms, modo %lu]: tipo %04lx %08lx -> %08lx desde %08lx (%d)", GetTickCount(), *(DWORD *)ADDR_MODE_CURRENT, type, kind, dst, ra, seen[q].n);
            } else if (q == nseen && !full) { full = 1; logf_("cadena: tabla llena"); }
        }
        if (!g_netDiag) { oMsgSend(m, a, b); return; }
        for (i = 0; i < 512; i++) {
            MSGSITE *e = &g_msgSite[i];
            if (e->n && e->ra == ra && e->type == type && e->dst == dst) { e->n++; break; }
            if (!e->n) {
                e->ra = ra; e->type = type; e->kind = kind; e->dst = dst; e->n = 1;
                e->d0 = dp && !IsBadReadPtr(dp, 8) ? *(DWORD *)dp : 0; e->d1 = dp && !IsBadReadPtr(dp, 8) ? *(DWORD *)(dp + 4) : 0;
                break;
            }
        }
        if (i == 512) g_msgOver++;
    }
    oMsgSend(m, a, b);
}
/* exp125: intro del jugador 2. Al cargar el nivel el anfitrion manda la intro (cinematica, msg 0x20/0x21
 * al controlador del cliente, clase 2) justo cuando el jugador 2 pide entrar en la partida: le llega por
 * la red (0x454765) pero su controlador todavia no la atiende (0x45a120 no se llama) y se pierde. Se
 * guarda y se le vuelve a mandar cuando empieza su partida (aviso 0x1e). exp127: no desde el principio
 * sino desde el tiempo que lleva en el anfitrion (msg 0x21, datos +4 = tiempo de inicio). */
static volatile int g_cutHit;
/* exp130: intro sincronizada. El anfitrion guarda la primera cinematica que manda su controlador
 * (0x45a4d5) en el nivel; cuando aparece un jugador de otro cliente (0x619720 con id >= 1001) en los
 * primeros 2 minutos, se la vuelve a mandar a todos desde el principio (los dos la ven a la vez). */
/* g_intro: declarada arriba */
/* exp131: no al crear su personaje (aun no atiende cinematicas: la perdia otra vez) sino cuando, tras
 * el inicio de ronda, los personajes vuelven a estar vivos (5 -> 2, 0x56e0b0), 1,5 s despues */
static BYTE *g_cutWatch;   /* exp129: ultima cinematica con banda sonora (reloj en +0x88), para comparar los dos juegos */
static DWORD g_cutWatchLog;
static struct { DWORD dst, type; BYTE d[8]; DWORD t; } g_cutPend;
static DWORD g_cutReplayAt;
static void cut_replay(void)
{
    BYTE *m, *d;
    float t0 = 0.f, t;
    if (g_cutPend.type == 0x21) memcpy(&t0, g_cutPend.d + 4, 4);
    t = t0 + (GetTickCount() - g_cutPend.t) / 1000.f;
    m = ((BYTE *(__cdecl *)(int, int, int, int))0x4531e0)(0x21, 8, 0, 0);
    if (!m) return;
    d = ((BYTE *(__thiscall *)(void *))0x416370)(m);
    if (d) { memcpy(d, g_cutPend.d, 8); memcpy(d + 4, &t, 4); }
    *(DWORD *)m = 2;
    *(DWORD *)(m + 4) = g_cutPend.dst;
    g_cutHit = 0;
    oMsgSend(m, 1, 0);
    logf_("intro: cinematica %d de %08lx reenviada al jugador local desde %.1f s -> %s", *(WORD *)g_cutPend.d, g_cutPend.dst, t, g_cutHit ? "atendida" : "NO atendida");
    g_cutPend.dst = 0;
}
static void intro_reset(void)
{
    memset(&g_intro, 0, sizeof g_intro);
    g_cutPend.dst = 0; g_cutReplayAt = 0;
}
/* exp149: pantalla "Objectives / Click Ready" (menu 0x4d, estado de pantalla 6). La piden 0x56851e,
 * 0x6075a3 y 0x60ae0d con 0x4a2010(1) (bandera 0x7adb1d); su boton Ready (0x4c5150) marca +0x68 y
 * llama a 0x609d10, que manda al servidor el mensaje 0x803e del jugador local (0x4a1660(0)).
 * En el coop en red no se abre: el coop manda ese Ready por el jugador un momento despues. */
static DWORD g_readyAt, g_readyUntil;
static void __cdecl ready_screen(int arg)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        g_readyAt = GetTickCount() + 300;
        g_readyUntil = GetTickCount() + 20000;
        logf_("ready: pantalla de Ready evitada (pedida desde %p); se manda el Ready automatico", __builtin_return_address(0));
        return;
    }
    ((void (__cdecl *)(int))0x4a2010)(arg);
}
static void ready_tick(void)
{
    void *me;
    if (!g_readyAt || (int)(GetTickCount() - g_readyAt) < 0) return;
    me = ((void *(__cdecl *)(int))0x4a1660)(0);
    if (!me) {   /* el jugador local todavia no existe: se reintenta */
        if ((int)(GetTickCount() - g_readyUntil) >= 0) { g_readyAt = 0; logf_("ready: sin jugador local, Ready automatico cancelado"); }
        else g_readyAt = GetTickCount() + 250;
        return;
    }
    g_readyAt = 0;
    ((void (__cdecl *)(void))0x609d10)();
    logf_("ready: Ready automatico enviado (jugador local %p)", me);
}
static void intro_resend(void)
{
    BYTE *m = ((BYTE *(__cdecl *)(int, int, int, int))0x4531e0)(0x21, 8, 0, 0), *d;
    float z = 0.f;
    if (!m) return;
    d = ((BYTE *(__thiscall *)(void *))0x416370)(m);
    if (d) { memcpy(d, g_intro.d, 8); memcpy(d + 4, &z, 4); }
    *(DWORD *)m = 2;
    *(DWORD *)(m + 4) = g_intro.dst;
    oMsgSend(m, 1, 1);
    logf_("intro: cinematica %d de %08lx relanzada para todos desde el principio (el otro jugador acaba de aparecer, %lu s despues)",
          *(WORD *)g_intro.d, g_intro.dst, (GetTickCount() - g_intro.t) / 1000);
}
static void __cdecl hkMsgSend(BYTE *m, int a, int b)
{
    int coop = g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
    if (coop && !g_intro.dst && m && !IsBadReadPtr(m, 0x1c) && *(DWORD *)m == 2 && *(WORD *)(m + 0x10) == 0x21 &&
        (DWORD)__builtin_return_address(0) == 0x45a4d5) {
        BYTE *dp = *(BYTE **)(m + 0x18);
        if (dp && !IsBadReadPtr(dp, 8)) {
            g_intro.dst = *(DWORD *)(m + 4); memcpy(g_intro.d, dp, 8); g_intro.t = GetTickCount(); g_intro.resent = 0;
            logf_("intro: cinematica %d de %08lx guardada como intro del nivel", *(WORD *)dp, g_intro.dst);
        }
    }
    if (g_log && coop && g_cutWatch && GetTickCount() - g_cutWatchLog >= 2000) {
        g_cutWatchLog = GetTickCount();
        if (!IsBadReadPtr(g_cutWatch, 0x9c) && g_cutWatch[0x98])
            logf_("cinematica en curso [%lu ms]: reloj %.2f s", GetTickCount(), *(float *)(g_cutWatch + 0x88));
        else g_cutWatch = NULL;
    }
    if (coop) ready_tick();
    if (coop) wall04b_tick();   /* exp180 */
    if (coop) resp_inv_tick();   /* exp155 */
    if (coop && g_intro.at && (int)(GetTickCount() - g_intro.at) >= 0) {
        g_intro.at = 0;
        intro_resend();
    }
    if (coop && g_cutReplayAt && (int)(GetTickCount() - g_cutReplayAt) >= 0) {
        g_cutReplayAt = 0;
        if (g_cutPend.dst) cut_replay();
    }
    if (coop && m && !IsBadReadPtr(m, 0x1c) && *(DWORD *)m == 2 && (*(WORD *)(m + 0x10) == 0x20 || *(WORD *)(m + 0x10) == 0x21) &&
        (DWORD)__builtin_return_address(0) == 0x454765) {
        BYTE *dp = *(BYTE **)(m + 0x18);
        DWORD dst = *(DWORD *)(m + 4), type = *(WORD *)(m + 0x10);
        BYTE d[8] = {0};
        if (dp && !IsBadReadPtr(dp, 8)) memcpy(d, dp, 8);
        g_cutHit = 0;
        msgsend_body(m, a, b);
        if (!g_cutHit) {
            g_cutPend.dst = dst; g_cutPend.type = type; memcpy(g_cutPend.d, d, 8); g_cutPend.t = GetTickCount();
            logf_("intro: la cinematica %d de %08lx llego antes de entrar en la partida; se repetira al empezar", *(WORD *)d, dst);
        } else if (g_cutPend.dst == dst) g_cutPend.dst = 0;
        return;
    }
    msgsend_body(m, a, b);
}
/* exp92: 0x459850(evento, destino) dispara un evento del nivel (mensajes en cascada por 0x4592d0).
 * Se anota cada combinacion (evento, destino, quien llama) las primeras 3 veces, con la pila. */
typedef void (__cdecl *PFN_FIREEV)(DWORD, DWORD);
static PFN_FIREEV oFireEv;
static void __cdecl hkFireEv(DWORD ev, DWORD dst)
{
    if (g_log) {
        static struct { DWORD ev, dst, ra; int n; } seen[2048];
        static int nseen;
        DWORD *sp = (DWORD *)__builtin_frame_address(0), r[8] = {0}, i, k = 0;
        DWORD ra = (DWORD)__builtin_return_address(0);
        int q;
        for (q = 0; q < nseen; q++) if (seen[q].ev == ev && seen[q].dst == dst && seen[q].ra == ra) break;
        if (q == nseen && nseen < 2048) { seen[q].ev = ev; seen[q].dst = dst; seen[q].ra = ra; seen[q].n = 0; nseen++; }
        if (q < nseen && seen[q].n < 3) {
            seen[q].n++;
            for (i = 1; i < 96 && k < 8 && !IsBadReadPtr(sp + i, 4); i++) if (sp[i] > 0x401000 && sp[i] < 0x6b0000) r[k++] = sp[i];
            logf_("evento [%lu ms, modo %lu]: %04lx -> %08lx | pila %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", GetTickCount(),
                  *(DWORD *)ADDR_MODE_CURRENT, ev, dst, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
        }
    }
    oFireEv(ev, dst);
}
/* exp93: 0x57bc70 (thiscall, entidad + 0x28): si la vida (base + desplazamiento + 8) llega a 0 y el
 * temporizador (-8) es 0 y hay destino al morir (-0xc, 0x3e7 = ninguno), manda el mensaje 5 a ese
 * destino (0x455ea0); asi la tripulacion muerta del tanque cumple el objetivo 7 de Supply Raid en la
 * campana. Antes: si 0x768be4 esta puesto y vtabla[0] da 0, no hace nada. Se anota cada entidad muerta. */
typedef void (__fastcall *PFN_DEADUPD)(BYTE *, void *);
static PFN_DEADUPD oDeadUpd;
static void __fastcall hkDeadUpd(BYTE *e, void *unused)
{
    float hp = 1.f, t0 = 0.f;
    DWORD tgt = 0;
    int ok = g_log && e && !IsBadReadPtr(e - 0x28, 0x30) && !IsBadReadPtr(*(BYTE **)(e - 0x24), 12);
    if (ok) {
        BYTE *vb = *(BYTE **)(e - 0x24);
        if (!IsBadReadPtr(e + *(int *)(vb + 8) + 8, 4)) hp = *(float *)(e + *(int *)(vb + 8) + 8); else ok = 0;
        tgt = *(DWORD *)(e - 0xc); t0 = *(float *)(e - 8);
    }
    oDeadUpd(e, unused);
    /* exp94: seguimiento de los tanques (vtabla 0x7174b0): primera vez que se revisan y cada cambio de vida */
    if (ok && *(DWORD *)(e - 0x28) == 0x7174b0) {
        static BYTE *tk[32]; static float thp[32]; static int ntk;
        int q;
        for (q = 0; q < ntk && tk[q] != e; q++) ;
        if (q == ntk && ntk < 32) { tk[ntk] = e; thp[ntk] = -12345.f; ntk++; }
        if (q < ntk && thp[q] != hp) {
            logf_("tanque [%lu ms, modo %lu]: entidad %p vida %.2f -> %.2f, destino al morir %08lx, temporizador %.2f", GetTickCount(),
                  *(DWORD *)ADDR_MODE_CURRENT, e - 0x28, thp[q], hp, tgt, *(float *)(e - 8));
            thp[q] = hp;
        }
    }
    if (ok && hp == 0.f) {
        static BYTE *seen[256]; static int n;
        int q;
        for (q = 0; q < n && seen[q] != e; q++) ;
        if (q == n && n < 256) {
            seen[n++] = e;
            logf_("muerto [%lu ms, modo %lu]: entidad %p (vtabla %08lx) destino al morir %08lx, temporizador %.2f -> %.2f, 0x768be4=%d%s",
                  GetTickCount(), *(DWORD *)ADDR_MODE_CURRENT, e - 0x28, *(DWORD *)(e - 0x28), tgt, t0, *(float *)(e - 8),
                  *(BYTE *)0x768be4, (t0 == 0.f && *(float *)(e - 8) != 0.f) ? " -> MENSAJE ENVIADO" : "");
        }
    }
}
/* exp95 (Supply Raid, objetivo 7): online el tanque con tripulacion nunca pasa por 0x57bc70, asi que
 * al morir no avisa a su destino (0x18aed) y el objetivo no se cumple. Cada medio segundo se buscan
 * en las listas de entidades (tablas hash {cubetas, cuenta}, cadena e[0]=entidad, e[2]=siguiente) las
 * de vtabla 0x7174b0; si una tiene vida 0, temporizador 0 y destino, se le pasa 0x57bc70 a mano. */
static void tank_scan(void)
{
    static const DWORD lists[] = {0x75a380, 0x75a340, 0x75a354, 0x75a378, 0x75a51c};
    static BYTE *seen[64]; static float shp[64]; static int nseen;
    static DWORD last;
    int l;
    if (!g_online || *(DWORD *)ADDR_MODE_CURRENT != MODE_COOP_NET || GetTickCount() - last < 500) return;
    last = GetTickCount();
    for (l = 0; l < 5; l++) {
        BYTE **bk; DWORD cnt, i;
        if (IsBadReadPtr((void *)lists[l], 8)) continue;
        bk = *(BYTE ***)lists[l]; cnt = *(DWORD *)(lists[l] + 4);
        if (!bk || cnt == 0 || cnt > 4096 || IsBadReadPtr(bk, cnt * 4)) continue;
        for (i = 0; i < cnt; i++) {
            BYTE *e = bk[i];
            int guard = 0;
            while (e && guard++ < 256 && !IsBadReadPtr(e, 12)) {
                BYTE *a = *(BYTE **)e, *vb;
                e = *(BYTE **)(e + 8);
                if (!a || IsBadReadPtr(a, 0x30) || *(DWORD *)a != 0x7174b0 || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
                vb = *(BYTE **)(a + 4);
                if (IsBadReadPtr(a + 0x28 + *(int *)(vb + 8) + 8, 4)) continue;
                {
                    float hp = *(float *)(a + 0x28 + *(int *)(vb + 8) + 8);
                    DWORD tgt = *(DWORD *)(a + 0x1c);
                    float tm = *(float *)(a + 0x20);
                    int q;
                    for (q = 0; q < nseen && seen[q] != a; q++) ;
                    if (q == nseen && nseen < 64) { seen[nseen] = a; shp[nseen] = -12345.f; nseen++; }
                    if (q < nseen && shp[q] != hp) {
                        if (g_log) logf_("tanque (lista %08lx): entidad %p vida %.2f -> %.2f, destino al morir %08lx, temporizador %.2f", lists[l], a, shp[q], hp, tgt, tm);
                        shp[q] = hp;
                    }
                    if (hp <= 0.f && tm == 0.f && tgt != 0x3e7 && tgt != 0) {
                        logf_("tanque %p destruido sin avisar: se le pasa la revision de muerte (destino %08lx)", a, tgt);
                        (oDeadUpd ? oDeadUpd : (PFN_DEADUPD)0x57bc70)(a + 0x28, NULL);
                    }
                }
            }
        }
    }
}
static void netdiag_dump(void)
{
    int i, j, done[256] = {0};
    logf_("F5: sitios que preguntaron \"es partida en red?\" (desbordados %ld):", g_netOver);
    for (j = 0; j < 256; j++) {
        int b = -1;
        for (i = 0; i < 256; i++) if (g_netSite[i].ra && !done[i] && (b < 0 || g_netSite[i].n > g_netSite[b].n)) b = i;
        if (b < 0) break;
        done[b] = 1;
        logf_("  %08lx (llamada en %08lx): %ld veces, %ld \"si\"", g_netSite[b].ra, g_netSite[b].ra - 5, g_netSite[b].n, g_netSite[b].yes);
    }
    memset(g_netSite, 0, sizeof g_netSite); g_netOver = 0;
    logf_("F5: mensajes entre entidades enviados (desbordados %ld):", g_msgOver);
    for (i = 0; i < 512 && g_msgSite[i].n; i++)
        logf_("  tipo %04lx a %08lx (origen %08lx) desde %08lx: %ld veces, datos %08lx %08lx", g_msgSite[i].type, g_msgSite[i].dst,
              g_msgSite[i].kind, g_msgSite[i].ra, g_msgSite[i].n, g_msgSite[i].d0, g_msgSite[i].d1);
    memset(g_msgSite, 0, sizeof g_msgSite); g_msgOver = 0;
}

/* Rutina de reaparicion multijugador (0x56f270): busca punto (0x61d570, llamada en 0x56f2dd) y
 * aparece en el (0x591860, llamada en 0x56f2f0); las misiones no tienen puntos multijugador.
 * En coop en red: si no hay punto, se coloca al personaje en el inicio de la mision (0x61d7c0)
 * y se devuelve un punto ficticio cuyo "aparecer" no hace nada mas; el resto de la rutina
 * original (estado vivo, avisos a los clientes) sigue igual. */
static BYTE g_fakePoint[64];
typedef void *(__cdecl *PFN_FINDPT)(void *);
typedef char (__fastcall *PFN_PTSPAWN)(void *, void *, void *);
static void *__cdecl resp_find(void *actor)
{
    void *p = ((PFN_FINDPT)0x61d570)(actor);
    if (!p && g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && oSpawn) {
        char ok = oSpawn(actor, 1);
        logf_("reaparicion: personaje %p en el inicio de la mision (%d)", actor, ok);
        if (ok) p = g_fakePoint;
    }
    return p;
}
/* exp124: donde aparecio cada jugador (punto y momento), para no poner al otro encima */
static struct { void *actor; float p[3]; DWORD t; } g_spawnAt[8];
static void spawn_note(void *actor, const float *p)
{
    int i, k = 0;
    for (i = 0; i < 8; i++) if (g_spawnAt[i].actor == actor || !g_spawnAt[i].actor) { k = i; break; }
    if (i == 8) for (i = 1; i < 8; i++) if (g_spawnAt[i].t < g_spawnAt[k].t) k = i;
    g_spawnAt[k].actor = actor; memcpy(g_spawnAt[k].p, p, 12); g_spawnAt[k].t = GetTickCount();
}
static char __fastcall resp_spawn(void *pt, void *unused, void *actor)
{
    char r;
    if (pt == g_fakePoint) return 1;
    r = ((PFN_PTSPAWN)0x591860)(pt, unused, actor);
    if (r && pt && !IsBadReadPtr((BYTE *)pt + 0x10, 12)) spawn_note(actor, (float *)((BYTE *)pt + 0x10));
    return r;
}

/* Cada punto de aparicion (SpawnPoint) tiene una mascara de modos (+0x34) que 0x591700 compara con
 * el numero de modo (0x60d4e0, llamada en 0x591787): 1 = un jugador, 2 = coop local, 8 = DM.
 * Los de las misiones no incluyen el 4: en coop en red se aceptan los de un jugador y coop local. */
static DWORD __cdecl spawn_modemask(void)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) return 1 | 2;
    return *(DWORD *)ADDR_MODE_CURRENT;
}
typedef char (__fastcall *PFN_CANSPAWN)(void *, void *, void *);
static PFN_CANSPAWN oCanSpawn;
static char __fastcall hkCanSpawn(void *pt, void *unused, void *actor)
{
    char r = oCanSpawn(pt, unused, actor), orig = r;
    /* En coop en red los puntos de la mision (los del single player; el de menor prioridad es el
     * inicio del jugador) se rechazan por comprobaciones de multijugador. Se fuerzan como en la
     * campana: valido si no se ha usado en los ultimos 5 s (+0x38 cuenta desde su ultimo uso;
     * aparecer lo pone a 0), asi cada jugador toma un punto distinto. */
    if (!r && g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && pt && !IsBadReadPtr((BYTE *)pt + 0x38, 4))
        r = *(float *)((BYTE *)pt + 0x38) >= 5.0f;
    /* y libre: si otro jugador vivo esta cerca, aparecer ahi deja a los dos trabados; se rechaza y el
     * juego toma el siguiente punto. exp124: contando tambien donde aparecio el otro en los ultimos 20 s.
     * exp129: 1,2 m (Meet the Courier: puntos a 0,7 y 1,7 m; Infiltrarse en la plaza: a 1,4 m). */
    if (r && !orig && pt) {
        int i;
        float *pp = (float *)((BYTE *)pt + 0x10);
        for (i = 0; i < 8; i++) {
            float dx, dz;
            if (!g_spawnAt[i].actor || g_spawnAt[i].actor == actor || GetTickCount() - g_spawnAt[i].t > 20000) continue;
            dx = g_spawnAt[i].p[0] - pp[0]; dz = g_spawnAt[i].p[2] - pp[2];
            if (g_spawnAt[i].p[1] - pp[1] > 2.0f || g_spawnAt[i].p[1] - pp[1] < -2.0f) continue;
            if (dx * dx + dz * dz < 1.2f * 1.2f) {
                if (g_csLogs < 200) logf_("  otro jugador %p aparecio a %.1f m del punto hace %lu ms", g_spawnAt[i].actor, sqrtf(dx * dx + dz * dz), GetTickCount() - g_spawnAt[i].t);
                r = 0; orig = 2; break;
            }
        }
    }
    if (r && !orig && pt) {
        int i;
        float *pp = (float *)((BYTE *)pt + 0x10);
        for (i = 0; i < 8; i++) {
            BYTE *a = (BYTE *)g_pActors[i];
            float dx, dz, dy;
            if (!a || a == (BYTE *)actor || IsBadReadPtr(a, 0x2e4) || *(DWORD *)a != 0x7197f8) continue;
            if (*(int *)(a + 0x2e0) != 2) continue;
            /* posicion actual: base virtual (actor+4 -> tabla, entrada +8) -> objeto en +0xc,
             * posicion en +8/+0xc/+0x10 (0x57b8c0 / 0x40dae0). +0x70 no es la posicion actual. */
            {
                BYTE *vb, *node;
                if (IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
                vb = *(BYTE **)(a + 4);
                if (IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
                node = *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc);
                if (!node || IsBadReadPtr(node + 8, 12)) continue;
                dx = *(float *)(node + 8) - pp[0]; dz = *(float *)(node + 0x10) - pp[2];
                dy = *(float *)(node + 0xc) - pp[1];
            }
            /* en otro piso (mas de 2 m por encima o por debajo) no estorba */
            if (dy > 2.0f || dy < -2.0f) continue;
            if (g_csLogs < 200) logf_("  otro jugador %p a %.1f m del punto (altura %+.1f m)", a, sqrtf(dx * dx + dz * dz), dy);
            if (dx * dx + dz * dz < 1.2f * 1.2f) { r = 0; orig = 2; break; }
        }
    }
    if (g_csLogs < 200 && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        BYTE *b = (BYTE *)pt;
        g_csLogs++;
        logf_("punto %p (%.1f, %.1f, %.1f) modos %lx equipos %lx prioridad %ld espera %.1f; personaje %p equipo %ld -> %s%s",
              pt, *(float *)(b + 0x10), *(float *)(b + 0x14), *(float *)(b + 0x18), *(DWORD *)(b + 0x34),
              *(DWORD *)(b + 0x30), *(long *)(b + 0x28), *(float *)(b + 0x38), actor,
              actor ? *(long *)((BYTE *)actor + 8) : -1L, r ? "SI" : "no", r && !orig ? " (forzado)" : orig == 2 ? " (ocupado por otro jugador)" : "");
    }
    return r;
}

/* F10: volcado del jugador local y del personaje (diagnostico de "no se puede mover") */
static void dump_block(const char *name, void *p, int len)
{
    int i;
    if (!p || IsBadReadPtr(p, len)) { logf_("volcado %s: sin datos", name); return; }
    logf_("volcado %s %p:", name, p);
    for (i = 0; i < len; i += 32) {
        DWORD *d = (DWORD *)((BYTE *)p + i);
        logf_("  +%03x %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", i, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
    }
}

/* Tablas "modo -> caso" del juego (indice = modo - 1). En PC el modo 4 cae en el caso de
 * "modo no reconocido" (sin reglas de partida: nadie aparece). Se le da el mismo caso que a los
 * modos 1 y 2 (reglas de campana "non-multiplayer game"), como en consola. */
static void patch_mode4_tables(void)
{
    static const struct { DWORD tbl; BYTE def; } T[] = {
        {0x60a3e8, 5}, {0x60cc6c, 5}, {0x60d47c, 5}, {0x60e5c4, 4},
        {0x60fcbc, 5}, {0x60fd8c, 5}, {0x613304, 5}, {0x615c88, 5},
    };
    int i, n = 0;
    for (i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        BYTE *b = (BYTE *)T[i].tbl;
        DWORD old;
        if (IsBadReadPtr(b, 4) || b[0] != b[1] || b[3] != T[i].def) continue;
        VirtualProtect(b + 3, 1, PAGE_EXECUTE_READWRITE, &old);
        /* objeto de reglas (cliente 0x60a3e8, servidor 0x615c88): el de Deathmatch (caso del modo 8),
         * que sabe recibir jugadores que se unen; el de campana tiene esa funcion vacia */
        b[3] = b[1];
        VirtualProtect(b + 3, 1, old, &old);
        n++;
    }
    logf_("online: %d/%d tablas de modo ajustadas para el coop en red", n, (int)(sizeof T / sizeof T[0]));
}

/* environments\mp_01a.pc -> environments\level01a.pc (conservando la extension) */
static int level_redirect(const char *in, char *out, int outsz)
{
    const char *m, *ext;
    if (!g_online || !in || *(DWORD *)ADDR_MODE_CURRENT != (DWORD)g_onlineRules) return 0;
    if (!strstr(in, "nvironment") && !strstr(in, "NVIRONMENT")) return 0;
    m = strstr(in, "mp_"); if (!m) m = strstr(in, "MP_");
    ext = m ? strrchr(m, '.') : NULL;
    if (!ext || strchr(m, '\\') || strchr(m, '/')) return 0;
    snprintf(out, outsz, "%.*s%s%s", (int)(m - in), in, g_onlineLevel, ext);
    return 1;
}

/* ---- Controles del jugador 2 ---- */
typedef DWORD *(__cdecl *PFN_GETCTRL)(int);
static PFN_GETCTRL oGetCtrl;
static DWORD g_p2Block[64];

static DWORD *__cdecl hkGetCtrl(int idx)
{
    DWORD *r = oGetCtrl(idx);
    int i, k;
    if (idx != 1 || !r || !g_p2Pad || *(DWORD *)ADDR_MODE_CURRENT != 2) return r;
    for (i = 0; i < NUM_SLOTS; i++) g_p2Block[i] = 0;   /* nada de teclado/raton para el J2 */
    g_p2Block[0] = g_axis[0]; g_p2Block[1] = g_axis[1];
    g_p2Block[2] = g_axis[2]; g_p2Block[3] = g_axis[3];
    for (i = 0; g_p2Actions[i].key; i++)
        for (k = 0; k < 3 && g_p2Actions[i].slots[k] >= 0; k++)
            g_p2Block[g_p2Actions[i].slots[k]] = g_p2Buttons[i];
    logf_("jugador 2: controles de mando asignados");
    return g_p2Block;
}

/* ---- Autoapuntado de consola ----
 * 0x570aa0 (thiscall, arg = orden del jugador): aplica la orden de cada frame.
 * Bits de cmd+0x0c: 0x08 = fijar objetivo (mantener), 0x20 = cambiar objetivo,
 * 0x4000 = modo autoapuntado (pone el sistema en modo 1, el unico en que "fijar" funciona).
 * En PC nunca se envia 0x4000, asi que "Lock Target" (Q / L1) no hacia nada. */
/* Que jugador local (0/1) controla esta entidad: se busca un puntero a ella dentro de los
 * objetos de jugador local (array en 0x7adb10, n en 0x7adb14, 0x2a4 bytes cada uno). -1 = desconocido */
static int player_of_entity(void *ent)
{
    static void *cacheEnt[4]; static int cacheIdx[4]; static int n;
    DWORD **arr = *(DWORD ***)0x7adb10;
    int cnt = *(int *)0x7adb14, i, j;
    for (i = 0; i < n; i++) if (cacheEnt[i] == ent) return cacheIdx[i];
    if (!arr || cnt <= 0 || cnt > 4 || IsBadReadPtr(arr, cnt * 4)) return -1;
    if (g_log && n < 4 && !IsBadReadPtr(ent, 0x300)) {   /* diagnostico: valores compartidos */
        static void *logged[8]; static int nl; int q, seen = 0;
        for (q = 0; q < nl; q++) if (logged[q] == ent) seen = 1;
        if (!seen && nl < 8) {
            logged[nl++] = ent;
            for (i = 0; i < cnt; i++) {
                DWORD *obj = arr[i]; int e;
                if (!obj || IsBadReadPtr(obj, 0x2a4)) continue;
                for (j = 0; j < 0x2a4 / 4; j++) {
                    DWORD v = obj[j];
                    if (v < 0x100 || v == 0xffffffff) continue;
                    for (e = 0; e < 0x300 / 4; e++)
                        if (((DWORD *)ent)[e] == v)
                            logf_("  enlace? entidad %p +0x%x == local%d +0x%x = %08lx", ent, e * 4, i, j * 4, v);
                }
            }
        }
    }
    for (i = 0; i < cnt; i++) {
        DWORD *obj = arr[i];
        if (!obj || IsBadReadPtr(obj, 0x2a4)) continue;
        for (j = 0; j < 0x2a4 / 4; j++) if (obj[j] == (DWORD)ent) {
            logf_("entidad %p = jugador local %d (offset 0x%x)", ent, i, j * 4);
            if (n < 4) { cacheEnt[n] = ent; cacheIdx[n] = i; n++; }
            return i;
        }
    }
    return -1;
}

typedef void (__fastcall *PFN_APPLYCMD)(void *self, void *unused, BYTE *cmd);
static PFN_APPLYCMD oApplyCmd;

/* Cada objeto de jugador local (0x7adb10[i], 0x2a4 bytes) lleva su propia orden dentro
 * (en +0x14). Si la orden aplicada esta dentro de uno de ellos, sabemos de que jugador es. */
static int player_of_cmd(const BYTE *cmd, void *ent)
{
    static void *cacheEnt[4]; static int cacheIdx[4], nc;
    DWORD **arr = *(DWORD ***)0x7adb10;
    int cnt = *(int *)0x7adb14, i, hit = -1, hits = 0;
    for (i = 0; i < nc; i++) if (cacheEnt[i] == ent) return cacheIdx[i];
    if (!arr || cnt <= 0 || cnt > 4 || IsBadReadPtr(arr, cnt * 4)) return -1;
    for (i = 0; i < cnt; i++) {
        const BYTE *o = (const BYTE *)arr[i];
        if (!o || IsBadReadPtr(o, 0x2a4)) continue;
        if (cmd >= o && cmd < o + 0x2a4) { hit = i; hits = 1; break; }
        if (!memcmp(cmd, o + 0x14, 0x18)) { hit = i; hits++; }   /* la orden es una copia de la del jugador */
    }
    if (hits == 1 && ent && nc < 4) {
        cacheEnt[nc] = ent; cacheIdx[nc] = hit; nc++;
        logf_("entidad %p = jugador local %d", ent, hit);
    }
    return hits == 1 ? hit : -1;
}

static int lock_pressed(int player);
static int g_applyLogs;
static void __fastcall hkApplyCmd(void *self, void *unused, BYTE *cmd)
{
    if (cmd && !IsBadWritePtr(cmd + 0x0c, 4)) {
        DWORD *flags = (DWORD *)(cmd + 0x0c), before = *flags;
        int p = player_of_cmd(cmd, self), lock = lock_pressed(p);
        if (p >= 0) {
            if (g_autoAim == 2) { *flags |= 0x4000; *flags &= ~0x2000UL; }
            if (g_autoAim && lock) { *flags |= 0x08 | 0x4000; *flags &= ~0x2000UL; }
        }
        if (g_log && g_applyLogs < 600 && (lock || g_applyLogs < 12 || before != *flags)) {
            g_applyLogs++;
            logf_("aplicar orden: jugador %d (orden %p, entidad %p), lock=%d, flags %08lx -> %08lx",
                  p, cmd, self, lock, before, *flags);
        }
    }
    oApplyCmd(self, unused, cmd);
    /* Diagnostico: estado del sistema de autoapuntado de la entidad (puntero en +0x1ec):
     * +0 modo (0 nada, 1 fijable, 2 defecto), +4 angulo del cono, +8 alcance, +0xc fijando,
     * +0x158 objetivo elegido, +0x15c candidatos, +0x170 entidad duena */
    if (g_log && self && !IsBadReadPtr((BYTE *)self + 0x1ec, 4)) {
        static DWORD lastSig[4]; static int nLogs;
        BYTE *at = *(BYTE **)((BYTE *)self + 0x1ec);
        int p = player_of_cmd(cmd, self);
        if (at && !IsBadReadPtr(at, 0x174) && p >= 0 && p < 4 && nLogs < 500) {
            DWORD sig = *(DWORD *)at ^ (at[0xc] << 8) ^ (*(DWORD *)(at + 0x158) << 12) ^ (*(DWORD *)(at + 0x15c) << 20);
            if (sig != lastSig[p]) {
                lastSig[p] = sig; nLogs++;
                logf_("autoapuntado J%d: modo=%ld cono=%.2f alcance=%.1f fijando=%d objetivo=%ld candidatos=%ld",
                      p + 1, *(LONG *)at, *(float *)(at + 4), *(float *)(at + 8), at[0xc],
                      *(LONG *)(at + 0x158), *(LONG *)(at + 0x15c));
            }
        }
    }
}

/* ---- Autoapuntado v2: inyectar el fijado al empaquetar la orden de cada jugador local ----
 * Vtable del jugador local 0x719100, entrada 3 = actualizacion (thiscall, sin argumentos);
 * el objeto guarda su indice local en +0x70.
 * 0x5a0cb0 = codificador de la orden (thiscall sobre la orden, arg = flujo de bits);
 * flags en orden+0x0c. Si el jugador tiene pulsada su tecla Lock Target (bloque de controles,
 * posicion 14), se anaden 0x08 (fijar) y 0x4000 (modo autoapuntado). */
#define ADDR_LOCAL_VTABLE   0x719100
#define ADDR_CMD_ENCODE     0x5a0cb0
#define SLOT_LOCK_TARGET    14
static volatile int g_curLocal = -1;
static int g_encLogs;
typedef void (__fastcall *PFN_LOCALUPD)(void *self, void *unused);
static PFN_LOCALUPD oLocalUpd;
/* F11 (prueba): suicidio del jugador de esta ventana. 0x606ff0 = "pedir suicidio" del cliente
 * multijugador (mensaje 0x8037 al servidor); se llama desde el hilo del juego. */
static volatile LONG g_suicideReq;
/* 0x4a5d80 Mision::Iniciar(mision): fija 0x757530 y carga los objetivos (0x4a5580 recoge las
 * entidades de objetivo del nivel; el numero queda en 0x7ae2b8). Diagnostico. */
typedef void (__cdecl *PFN_MSTART)(int);
static PFN_MSTART oMStart;
static void __cdecl hkMStart(int m)
{
    void *ra = __builtin_return_address(0);
    oMStart(m);
    logf_("mision iniciada: %d [desde %p] -> %ld objetivos", m, ra, *(long *)0x7ae2b8);
}

/* 0x594c40 Snipe VolumeTrigger::Comprobar(disparar), thiscall, ret 4. El tipo de zona esta en
 * +0x40: 0 = algun jugador dentro, 1 = TODOS los jugadores vivos dentro (0x5954d0 filtra a los
 * vivos). Los muros invisibles del coop y escondites como el de "Abandonar la plaza" esperan a
 * todos; en coop en red, con 3-4 jugadores cada uno a su aire, se tratan como "algun jugador".
 * +0x38 = estado (jugadores dentro) tras la comprobacion. */
/* diagnostico: primera vez que se revisa cada zona (tipo, datos y posicion) */
static int seen_trigger(void *t)
{
    int i;
    for (i = 0; i < 512; i++) {
        if (g_seenTrig[i] == t) return 1;
        if (!g_seenTrig[i]) { g_seenTrig[i] = t; return 0; }
    }
    return 1;
}
typedef void (__fastcall *PFN_VTRIG)(void *, void *, int);
static PFN_VTRIG oVTrig;
static int g_vtLogs;
static void __fastcall hkVTrig(void *self, void *unused, int fire)
{
    BYTE *t = (BYTE *)self;
    if (g_log && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && t && !IsBadReadPtr(t, 0x48) && !seen_trigger(self))
        logf_("zona de volumen %p: tipo %ld, caja (%.1f, %.1f, %.1f)-(%.1f, %.1f, %.1f)", self, *(long *)(t + 0x40),
              *(float *)(t + 0x20), *(float *)(t + 0x24), *(float *)(t + 0x28), *(float *)(t + 0x2c), *(float *)(t + 0x30), *(float *)(t + 0x34));
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && t && !IsBadWritePtr(t + 0x38, 12)
        && *(DWORD *)(t + 0x40) == 1) {
        BYTE before = t[0x38];
        *(DWORD *)(t + 0x40) = 0;
        oVTrig(self, unused, fire);
        *(DWORD *)(t + 0x40) = 1;
        if (t[0x38] != before && g_vtLogs < 200) {
            g_vtLogs++;
            logf_("zona \"todos los jugadores\" %p: %s (cuenta como algun jugador)", self, t[0x38] ? "ACTIVADA" : "desactivada");
        }
        return;
    }
    oVTrig(self, unused, fire);
}

/* 0x593580 Snipe ProximityTrigger::Actualizar (thiscall, sin argumentos). Si +0x34 == 0 exige
 * que TODOS los jugadores vivos esten juntos (cada pareja a menos del radio de +0x2c) antes de
 * mirar su condicion (+0x38); asi funcionan los muros invisibles del coop ("I think I should
 * wait here"). En coop en red se omite esa exigencia (+0x34 = 1 durante la llamada). +0x30 =
 * activado. */
typedef void (__fastcall *PFN_PTRIG)(void *, void *);
static PFN_PTRIG oPTrig;
static int g_ptLogs;
static void __fastcall hkPTrig(void *self, void *unused)
{
    BYTE *t = (BYTE *)self;
    if (g_log && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && t && !IsBadReadPtr(t, 0x48) && !seen_trigger(self))
        logf_("zona de proximidad %p: modo jugadores %ld, condicion %ld, radio %.1f, punto (%.1f, %.1f, %.1f)", self,
              *(long *)(t + 0x34), *(long *)(t + 0x38), *(float *)(t + 0x2c), *(float *)(t + 0x20), *(float *)(t + 0x24), *(float *)(t + 0x28));
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && t && !IsBadWritePtr(t + 0x30, 8)
        && *(DWORD *)(t + 0x34) == 0) {
        BYTE before = t[0x30];
        *(DWORD *)(t + 0x34) = 1;
        oPTrig(self, unused);
        *(DWORD *)(t + 0x34) = 0;
        if (t[0x30] != before && g_ptLogs < 200) {
            g_ptLogs++;
            logf_("zona \"jugadores juntos\" %p (radio %.1f, tipo %ld): %s sin exigir que esten juntos",
                  self, *(float *)(t + 0x2c), *(long *)(t + 0x38), t[0x30] ? "ACTIVADA" : "desactivada");
        }
        return;
    }
    oPTrig(self, unused);
}

/* 0x592f10 Snipe PlayerStatusTrigger::Condicion (thiscall, devuelve bool): tipo en +0x24
 * (0-2 postura?, 8 = 0x73619c es 1 u 8, 9 = es 2, 10 = es 4...). Diagnostico de muros de coop. */
typedef char (__fastcall *PFN_PSTRIG)(void *, void *);
static PFN_PSTRIG oPSTrig;
static char __fastcall hkPSTrig(void *self, void *unused)
{
    char r = oPSTrig(self, unused);
    if (g_log && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && self && !IsBadReadPtr((BYTE *)self + 0x24, 4)) {
        int i;
        for (i = 0; i < 256 && g_seenPS[i] && g_seenPS[i] != self; i++) ;
        if (i < 256 && !g_seenPS[i]) {
            g_seenPS[i] = self;
            logf_("condicion de jugador %p: tipo %ld -> %d (0x73619c = %ld)", self, *(long *)((BYTE *)self + 0x24), r, *(long *)0x73619c);
        }
    }
    return r;
}

/* exp96: lista de objetivos (pantalla de Inteligencia 0x4ac8xx y brujula). 0x7ae238[i] (cuantos:
 * 0x7ae2b8) -> registro; registro+0xc = marcador (vtabla 0x71c924, clase 0x800c): +0x10 posicion,
 * +0x20 tipo (3 principal, 4 secundario, 6 oculto), +0x28 GUID, +0x2c completado, +0x2e visible.
 * Solo los cambia el mensaje 0x14 (0x580ac0 -> 0x59a9c0). 0x7584b0/b4 = objetivo de la brujula. */
typedef char (__fastcall *PFN_MARKMSG)(BYTE *, void *, BYTE *);
static PFN_MARKMSG oMarkMsg;
static char __fastcall hkMarkMsg(BYTE *mk, void *unused, BYTE *m)
{
    static int n;
    if (g_log && n < 80 && m && !IsBadReadPtr(m, 0x1c) && *(WORD *)(m + 0x10) == 0x14) {
        n++;
        logf_("objetivo: marcador %p recibe 0x14 de %08lx (tipo antes %ld)", mk, *(DWORD *)(m + 4), mk && !IsBadReadPtr(mk, 0x30) ? *(long *)(mk + 0x20) : -1);
    }
    return oMarkMsg(mk, unused, m);
}
static void obj_dump(void)
{
    static DWORD last, sig;
    DWORD now = GetTickCount(), h = 2166136261u;
    long n = *(long *)0x7ae2b8, i;
    char buf[1400];
    int len;
    if (!g_log || now - last < 1000) return;
    last = now;
    if (n < 0 || n > 32) n = 0;
    for (i = 0; i < n; i++) {
        BYTE *r = *(BYTE **)(0x7ae238 + i * 4), *mk = r && !IsBadReadPtr(r, 0x10) ? *(BYTE **)(r + 0xc) : NULL;
        h = (h ^ (DWORD)mk) * 16777619u;
        if (mk && !IsBadReadPtr(mk, 0x34)) h = (h ^ *(DWORD *)(mk + 0x20) ^ (*(DWORD *)(mk + 0x2c) << 4) ^ *(DWORD *)(mk + 0x28)) * 16777619u;
    }
    h ^= *(DWORD *)0x7584b0 * 31 + *(DWORD *)0x7584b4 + (DWORD)n * 7 + *(DWORD *)0x757530 * 131;
    if (h == sig) return;
    sig = h;
    len = snprintf(buf, sizeof buf, "objetivos [modo %lu, mision %ld]: %ld, brujula guid %08lx idx %ld:", *(DWORD *)ADDR_MODE_CURRENT,
                   *(long *)0x757530, n, *(DWORD *)0x7584b0, *(long *)0x7584b4);
    for (i = 0; i < n && len < (int)sizeof buf - 80; i++) {
        BYTE *r = *(BYTE **)(0x7ae238 + i * 4), *mk = r && !IsBadReadPtr(r, 0x10) ? *(BYTE **)(r + 0xc) : NULL;
        if (mk && !IsBadReadPtr(mk, 0x34))
            len += snprintf(buf + len, sizeof buf - len, " [%ld %p t%ld g%lx c%d v%d (%.0f,%.0f,%.0f)]", i, mk, *(long *)(mk + 0x20), *(DWORD *)(mk + 0x28),
                            mk[0x2c], mk[0x2e], *(float *)(mk + 0x10), *(float *)(mk + 0x14), *(float *)(mk + 0x18));
        else len += snprintf(buf + len, sizeof buf - len, " [%ld %p sin marcador]", i, r);
    }
    logf_("%s", buf);
}

/* exp174: huecos de impacto. Todo lo que una bala o una mirada puede tocar ocupa una casilla de 768 (0x8052f8,
 * 12 bytes: +0 siguiente libre, +4 guid, +8 celdas; +0x2400 en uso, +0x2404 lista de libres). 0x61fb60 las
 * reparte cada cuadro recorriendo la lista del cliente 0x75a4fc (componente +0x28 = su casilla), pero el juego
 * no las devuelve al destruir algo (armas soltadas, objetos recogidos, soldados). Cuando se acaban, lo que
 * aparece es intocable: dispara, pero nadie le acierta. Cada segundo se sueltan las que no son de nadie con
 * 0x620290(casilla), que solo usa el numero; a quien no tenia, el juego se la da en el cuadro siguiente.
 * Los impactos se calculan en el PC de quien dispara: hace falta en todos. */
#define LOS_MAX 768
static void los_gc_tick(void)
{
    static BYTE own[LOS_MAX];   /* 1 = tiene dueno, 2 = libre */
    static DWORD last, lastFull;
    static int logs;
    BYTE *m = (BYTE *)0x8052f8, *f;
    DWORD *list = (DWORD *)0x75a4fc, **bk, *node;
    int used, nf = 0, n, b, i, seen = 0, freed = 0;
    if (GetTickCount() - last < 1000 || !coop_net_now()) return;
    last = GetTickCount();
    bk = (DWORD **)list[0]; n = (int)list[1]; used = *(int *)(m + 0x2400);
    if (!*(BYTE *)0x75e540 || used <= 0 || used > LOS_MAX || !bk || n <= 0 || n > 4096 || IsBadReadPtr(bk, n * 4)) return;
    memset(own, 0, sizeof own);
    for (f = *(BYTE **)(m + 0x2404); f; f = *(BYTE **)f) {
        i = (int)(f - m);
        if (f < m || i >= LOS_MAX * 12 || i % 12 || own[i / 12] || ++nf > LOS_MAX) return;   /* no es lo esperado: no tocar */
        own[i / 12] = 2;
    }
    if (used + nf > LOS_MAX) return;
    for (b = 0; b < n; b++)
        for (node = bk[b]; node && !IsBadReadPtr(node, 12); node = (DWORD *)node[2]) {
            BYTE *c = (BYTE *)node[0];
            if (!c || IsBadReadPtr(c, 0x2c)) continue;
            seen++;
            i = *(int *)(c + 0x28);
            if (i >= 0 && i < LOS_MAX && !own[i]) own[i] = 1;
        }
    if (!seen) return;
    for (i = 0; i < used + nf; i++)
        if (!own[i]) {
            int k = i;
            ((void (__fastcall *)(void *, void *, int *))0x620290)(m, NULL, &k);
            freed++;
        }
    if (freed && logs < 200) { logs++; logf_("huecos de impacto: %d devueltos (habia %d en uso de %d, %d entidades)", freed, used, LOS_MAX, seen); }
    if (*(int *)(m + 0x2400) >= LOS_MAX && GetTickCount() - lastFull > 30000) {
        lastFull = GetTickCount();
        logf_("AVISO: los %d huecos de impacto estan ocupados (%d entidades): lo nuevo no se podra tocar", LOS_MAX, seen);
    }
}
static void __fastcall hkLocalUpd(void *self, void *unused)
{
    obj_dump();
    int prev = g_curLocal;
    g_gameTid = GetCurrentThreadId();
    los_gc_tick();   /* exp174 */
    cheats_tick();   /* exp177 */
    reb_tick();   /* exp175 */
    if (g_suicideReq && InterlockedExchange(&g_suicideReq, 0)) {
        char ok = ((char (__cdecl *)(void))0x606ff0)();
        logf_("F11: suicidio pedido al servidor (%s)", ok ? "enviado" : "rechazado");
    }
    /* en red los objetivos se cargan antes de que existan las entidades del nivel y la lista
     * queda vacia: con el jugador ya en el nivel (~2 s), se cargan otra vez (una vez por nivel) */
    /* exp100: en el jugador 2 los marcadores de objetivos (lista 0x75a54c: {cubetas, cuantas},
     * nodos {entidad, ant, sig}) llegan del anfitrion de a poco (Supply Raid: 2, luego 1 de 8). Cada
     * segundo se cuentan y, si cambio el numero, se rearma la lista de objetivos (0x4a5580 libera los
     * registros y los vuelve a crear), solo con los menus cerrados (0x7adb1a). El anfitrion no lo
     * necesita: los tiene todos desde el principio. */
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && !*(BYTE *)0x804a14 && ++g_objFrames > 120
        && (g_objFrames - 120) % 60 == 0 && !*(BYTE *)0x7adb1a) {
        long m = *(long *)0x757530;
        DWORD **bk = *(DWORD ***)0x75a54c, nb = *(DWORD *)0x75a550, b;
        int n = 0;
        if (bk && nb && nb < 0x10000 && !IsBadReadPtr(bk, nb * 4))
            for (b = 0; b < nb; b++) {
                DWORD *e = bk[b];
                while (e && n < 1000 && !IsBadReadPtr(e, 12)) { n++; e = (DWORD *)e[2]; }
            }
        if (m >= 0 && n != g_objMk) {
            long before = *(long *)0x7ae2b8;
            ((void (__cdecl *)(int))0x4a5580)((int)m);
            logf_("objetivos: %d marcadores (antes %d) en la mision %ld; lista rearmada %ld -> %ld (cuadro %d)",
                  n, g_objMk, m, before, *(long *)0x7ae2b8, g_objFrames);
            g_objMk = n;
        }
    }
    /* fin de mision: en un jugador, el servidor local (0x614d80, que en red no se ejecuta) ve la
     * mision terminada (0x4a5a00: cumplida o fallida, pasada la espera) y pide el resumen y la
     * siguiente (0x6137d0: mensaje 0x802f con cumplida/fallida). En coop en red lo hace el
     * anfitrion (0x804a14 = servidor activo; 0x804a20 = ya pedido). */
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && *(BYTE *)0x804a14 && !*(BYTE *)0x804a20
        && ((char (__cdecl *)(void))0x4a5a00)()) {
        /* 0x6137d0 (la version de un jugador) solo llega al cliente del anfitrion: el jugador 2
         * se queda en el mapa anterior. Se usa la de red (0x615390, como el cambio de mapa
         * votado), que lo manda a todos con la mision de 0x757530: la misma si fallo
         * (reiniciar), la siguiente de la campana (tabla de misiones, campo 9) si se cumplio. */
        long cur = *(long *)0x757530, next = cur;
        int ok = *(BYTE *)0x7ae2e1;
        if (ok && cur >= 0 && cur < 64) {
            long n = *(long *)(0x757538 + cur * 40 + 36);
            if (n >= 0 && n < 64) next = n;
        }
        logf_("fin de mision: %s; mision %ld -> %ld (se manda a todos los jugadores)",
              ok ? "CUMPLIDA" : *(BYTE *)0x7ae2e0 ? "FALLIDA" : "otra causa", cur, next);
        /* como el cambio de mapa votado (que el jugador 2 sigue bien): mapa votado = la mision
         * elegida (0x75dc60) y avance completo del servidor (0x617d90: 0x615470 fija la mision y
         * prepara a los clientes, 0x615390 manda el mensaje, 0x617a70). Solo 0x615390 (exp50)
         * dejaba al jugador 2 fuera de la partida al cambiar de mision. */
        carry_mission_end(ok, cur, next);   /* exp154 */
        *(long *)0x75dc60 = next;
        ((void (__cdecl *)(void))0x617d90)();
        *(long *)0x75dc60 = -1;
        *(BYTE *)0x804a20 = 1;
    }
    g_curLocal = (self && !IsBadReadPtr((BYTE *)self + 0x70, 4)) ? *(int *)((BYTE *)self + 0x70) : -1;
    oLocalUpd(self, unused);
    g_curLocal = prev;
}

static int lock_pressed(int player)
{
    const BYTE *tbl = (const BYTE *)0x7685e8;
    DWORD in;
    if (player == 1 && g_p2Pad && *(DWORD *)ADDR_MODE_CURRENT == 2) in = g_p2Block[SLOT_LOCK_TARGET];
    else if (player == 0 || player == 1) in = ((DWORD *)0x818bf0)[SLOT_LOCK_TARGET];
    else return 0;
    return in && in < 0x215 && tbl[in];
}

typedef void (__fastcall *PFN_ENCODE)(BYTE *cmd, void *unused, void *stream);
static PFN_ENCODE oEncode;
static void __fastcall hkEncode(BYTE *cmd, void *unused, void *stream)
{
    if (cmd && !IsBadWritePtr(cmd + 0x0c, 4)) {
        DWORD *flags = (DWORD *)(cmd + 0x0c), before = *flags;
        int p = g_curLocal, lock = lock_pressed(p);
        if (g_autoAim == 2) { *flags |= 0x4000; *flags &= ~0x2000UL; }
        if (g_autoAim && lock) { *flags |= 0x08 | 0x4000; *flags &= ~0x2000UL; }
        if (g_log && g_encLogs < 400 && (lock || before != *flags || g_encLogs < 20)) {
            g_encLogs++;
            logf_("codificar orden: jugador local %d, lock=%d, flags %08lx -> %08lx", p, lock, before, *flags);
        }
    }
    oEncode(cmd, unused, stream);
}

/* ---- CreateFileA del exe: algunas texturas se abren directamente ---- */
typedef HANDLE (WINAPI *PFN_CF)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static PFN_CF oCreateFileA;
static HANDLE WINAPI hkCreateFileA(LPCSTR n, DWORD a, DWORD sh, LPSECURITY_ATTRIBUTES sa, DWORD cd, DWORD fl, HANDLE t)
{
    char alt[MAX_PATH];
    if (scope_redirect(n, alt, sizeof alt)) { logf_("mira (archivo): %s -> %s", n, alt); n = alt; }
    else if (level_redirect(n, alt, sizeof alt)) { logf_("online: archivo %s -> %s", n, alt); n = alt; }
    return oCreateFileA(n, a, sh, sa, cd, fl, t);
}

static void hook_iat_createfile(void)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; imp->Name; imp++) {
        IMAGE_THUNK_DATA *nm, *ad;
        if (_stricmp((char *)(base + imp->Name), "kernel32.dll")) continue;
        nm = (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk);
        ad = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        for (; nm->u1.AddressOfData; nm++, ad++) {
            DWORD old;
            if (IMAGE_SNAP_BY_ORDINAL(nm->u1.Ordinal)) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + nm->u1.AddressOfData))->Name, "CreateFileA")) continue;
            oCreateFileA = (PFN_CF)ad->u1.Function;
            VirtualProtect(&ad->u1.Function, 4, PAGE_READWRITE, &old);
            ad->u1.Function = (DWORD)hkCreateFileA;
            VirtualProtect(&ad->u1.Function, 4, old, &old);
            return;
        }
    }
}

/* ---- Red: prueba con dos copias del juego en el mismo PC ----
 * El juego usa un solo puerto (0x75704c, 3658 por defecto) para escuchar y para buscar/conectar.
 * Dos copias en el mismo PC no pueden escuchar las dos en el 3658. Si esta es la segunda copia
 * (mutex), su bind() al puerto del juego se hace en un puerto libre cualquiera; sigue enviando al 3658.
 * WSOCK32 por ordinal: 2 = bind, 4 = connect, 20 = sendto. */
static int g_secondInstance;
typedef int (WINAPI *PFN_BIND)(SOCKET, const struct sockaddr *, int);
typedef int (WINAPI *PFN_SENDTO)(SOCKET, const char *, int, int, const struct sockaddr *, int);
static PFN_BIND oBind, oConnect;
static PFN_SENDTO oSendTo;
static int g_sendLogs;

static unsigned short sa_port(const struct sockaddr *a) { return a ? ntohs(((const struct sockaddr_in *)a)->sin_port) : 0; }

static int WINAPI hkBind(SOCKET sk, const struct sockaddr *a, int len)
{
    int r;
    unsigned short port = sa_port(a), gamePort = *(unsigned short *)0x75704c;
    if (g_secondInstance && a && len >= (int)sizeof(struct sockaddr_in) && port && port == gamePort) {
        struct sockaddr_in alt = *(const struct sockaddr_in *)a;
        alt.sin_port = 0;   /* puerto libre cualquiera */
        r = oBind(sk, (struct sockaddr *)&alt, sizeof alt);
        {
            struct sockaddr_in got; int gl = sizeof got;
            getsockname(sk, (struct sockaddr *)&got, &gl);
            logf_("red: segunda copia, bind %u -> %u (resultado %d)", port, ntohs(got.sin_port), r);
        }
        return r;
    }
    r = oBind(sk, a, len);
    logf_("red: bind puerto %u (resultado %d, error %d)", port, r, r ? WSAGetLastError() : 0);
    return r;
}
static int WINAPI hkConnect(SOCKET sk, const struct sockaddr *a, int len)
{
    logf_("red: connect a %s:%u", a ? inet_ntoa(((const struct sockaddr_in *)a)->sin_addr) : "?", sa_port(a));
    return oConnect(sk, a, len);
}
static unsigned short local_port(SOCKET sk)
{
    struct sockaddr_in got; int gl = sizeof got;
    return getsockname(sk, (struct sockaddr *)&got, &gl) ? 0 : ntohs(got.sin_port);
}
static void hexline(char *out, const char *b, int n)
{
    int i; out[0] = 0;
    for (i = 0; i < n && i < 16; i++) sprintf(out + i * 3, "%02x ", (unsigned char)b[i]);
}
/* IP directa: la busqueda LAN manda "fe fd 02..." en broadcast al 3658, y todo lo demas (datos de la
 * partida, conexion) lo empieza el que se une hacia la IP que respondio. Con [Online] IPHost, ese mismo
 * paquete se manda tambien a esa IP: el anfitrion sale en la lista LAN aunque este en Internet. */
static struct sockaddr_in g_hostSa;
static volatile int g_hostOk, g_hostBusy;
static int g_hostLogs;
static unsigned short g_hostPort = 3658;
/* exp143: un nombre (DNS dinamico) se resuelve en su propio hilo. gethostbyname dentro del sendto del
 * juego pisaba el hostent que la busqueda LAN tenia en uso (crash al buscar partidas). */
static DWORD WINAPI host_dns_thread(void *arg)
{
    char *name = (char *)arg;
    WSADATA wd;
    struct hostent *h;
    WSAStartup(0x0101, &wd);
    h = gethostbyname(name);
    if (h && h->h_addr_list[0]) {
        g_hostSa.sin_addr.s_addr = *(unsigned long *)h->h_addr_list[0];
        g_hostOk = 1;
        logf_("red: IPHost %s -> %s:%u", name, inet_ntoa(g_hostSa.sin_addr), g_hostPort);
    } else logf_("red: IPHost '%s' no se pudo resolver", name);
    g_hostBusy = 0;
    return 0;
}
static int host_resolve(void)
{
    static char name[128];
    static DWORD lastTry;
    char *colon;
    unsigned long ip;
    if (g_hostOk) return 1;
    if (!g_hostAddr[0] || g_hostBusy || (lastTry && GetTickCount() - lastTry < 10000)) return 0;
    lastTry = GetTickCount();
    lstrcpynA(name, g_hostAddr, sizeof name);
    colon = strchr(name, ':');
    if (colon) { *colon = 0; g_hostPort = (unsigned short)atoi(colon + 1); if (!g_hostPort) g_hostPort = 3658; }
    memset(&g_hostSa, 0, sizeof g_hostSa);
    g_hostSa.sin_family = AF_INET;
    g_hostSa.sin_port = htons(g_hostPort);
    ip = inet_addr(name);
    if (ip != INADDR_NONE && ip != 0) {
        g_hostSa.sin_addr.s_addr = ip;
        g_hostOk = 1;
        logf_("red: IPHost %s:%u", inet_ntoa(g_hostSa.sin_addr), g_hostPort);
        return 1;
    }
    g_hostBusy = 1;
    {
        HANDLE t = CreateThread(NULL, 0, host_dns_thread, name, 0, NULL);
        if (t) CloseHandle(t); else g_hostBusy = 0;
    }
    return 0;
}
static int WINAPI hkSendTo(SOCKET sk, const char *b, int n, int fl, const struct sockaddr *a, int len)
{
    int r = oSendTo(sk, b, n, fl, a, len);
    unsigned short pt = sa_port(a);
    int bcast = a && ((const struct sockaddr_in *)a)->sin_addr.s_addr == INADDR_BROADCAST;
    if (bcast && pt == 3658 && g_hostAddr[0] && host_resolve()) {
        int r2 = oSendTo(sk, b, n, fl, (const struct sockaddr *)&g_hostSa, sizeof g_hostSa);
        if (g_hostLogs < 20) {
            g_hostLogs++;
            logf_("red: busqueda tambien a IPHost %s:%u (%d bytes, r=%d err=%d)", inet_ntoa(g_hostSa.sin_addr),
                  ntohs(g_hostSa.sin_port), n, r2, r2 < 0 ? WSAGetLastError() : 0);
        }
    }
    if (g_log && g_sendLogs < 150 && !(bcast && pt > 3658 && pt < 3758)) {
        char hx[64];
        g_sendLogs++; hexline(hx, b, n);
        logf_("red: sendto desde %u a %s:%u (%d bytes, r=%d err=%d) %s [llamado desde %p; sb=%08lx qr=%u]", local_port(sk),
              a ? inet_ntoa(((const struct sockaddr_in *)a)->sin_addr) : "?", pt, n, r, r < 0 ? WSAGetLastError() : 0, hx,
              __builtin_return_address(0), *(DWORD *)0x780d54, *(BYTE *)0x780de6);
    }
    return r;
}
typedef int (WINAPI *PFN_RECVFROM)(SOCKET, char *, int, int, struct sockaddr *, int *);
static PFN_RECVFROM oRecvFrom;
static int g_recvLogs;
static int WINAPI hkRecvFrom(SOCKET sk, char *b, int n, int fl, struct sockaddr *a, int *len)
{
    int r = oRecvFrom(sk, b, n, fl, a, len);
    if (g_log && r > 0 && g_recvLogs < 150) {
        char hx[64];
        g_recvLogs++; hexline(hx, b, r);
        logf_("red: recibido en %u desde %s:%u (%d bytes) %s", local_port(sk),
              a ? inet_ntoa(((struct sockaddr_in *)a)->sin_addr) : "?", sa_port(a), r, hx);
    }
    return r;
}

/* GameSpy cerro en 2014: sus servidores ya no existen. Si el nombre no se resuelve, el juego no
 * arranca el anunciador de partidas (QR2) y la partida no aparece ni en LAN. Los nombres
 * *.gamespy.com se resuelven a 127.0.0.1 (exp158; antes 192.0.2.1, que no responde: si el router tampoco avisa,
 * la comprobacion de disponibilidad espera ~15 s al arrancar; en 127.0.0.1 Windows rechaza al instante). */
typedef struct hostent *(WINAPI *PFN_GHBN)(const char *);
static PFN_GHBN oGetHostByName;
static struct hostent *WINAPI hkGetHostByName(const char *name)
{
    static struct hostent he;
    static struct in_addr addr;
    static char *list[2];
    struct hostent *r;
    if (name && strstr(name, "gamespy")) {
        /* exp157: sin consultar el DNS: GameSpy ya no existe y, si el router no contesta "no existe",
         * la consulta tarda ~15 s en fallar (al arrancar y al crear partida). */
        logf_("red: resolver %s -> sustituido por 127.0.0.1 (sin consultar el DNS)", name);
        addr.s_addr = inet_addr("127.0.0.1");
        list[0] = (char *)&addr; list[1] = NULL;
        he.h_name = (char *)name; he.h_aliases = NULL; he.h_addrtype = AF_INET; he.h_length = 4;
        he.h_addr_list = list;
        return &he;
    }
    r = oGetHostByName(name);
    logf_("red: resolver %s -> %s", name ? name : "?", r ? "ok" : "falla");
    return r;
}

static void hook_iat_wsock(void)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; imp->Name; imp++) {
        IMAGE_THUNK_DATA *nm, *ad;
        if (_stricmp((char *)(base + imp->Name), "wsock32.dll")) continue;
        nm = (IMAGE_THUNK_DATA *)(base + imp->OriginalFirstThunk);
        ad = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        for (; nm->u1.AddressOfData; nm++, ad++) {
            DWORD old, ord;
            void *hook = NULL;
            if (!IMAGE_SNAP_BY_ORDINAL(nm->u1.Ordinal)) continue;
            ord = IMAGE_ORDINAL(nm->u1.Ordinal);
            if (ord == 2)       { oBind = (PFN_BIND)ad->u1.Function;     hook = (void *)hkBind; }
            else if (ord == 4)  { oConnect = (PFN_BIND)ad->u1.Function;  hook = (void *)hkConnect; }
            else if (ord == 52) { oGetHostByName = (PFN_GHBN)ad->u1.Function; hook = (void *)hkGetHostByName; }
            else if (ord == 17) { oRecvFrom = (PFN_RECVFROM)ad->u1.Function; hook = (void *)hkRecvFrom; }
            else if (ord == 20) { oSendTo = (PFN_SENDTO)ad->u1.Function; hook = (void *)hkSendTo; }
            if (!hook) continue;
            VirtualProtect(&ad->u1.Function, 4, PAGE_READWRITE, &old);
            ad->u1.Function = (DWORD)hook;
            VirtualProtect(&ad->u1.Function, 4, old, &old);
        }
    }
    logf_("red: hooks de sockets %s%s", oBind && oSendTo ? "OK" : "INCOMPLETOS",
          g_secondInstance ? " (SEGUNDA COPIA en este PC: puerto local libre)" : "");
}

/* ---- Registro interno del juego (mensajes de depuracion que en PC no se muestran) ----
 * 0x60c760 printf de red ("GAME SERVER: ...", "GAME CLIENT: ..."), 0x497650 printf general. */
typedef void (__cdecl *PFN_GLOG)(const char *, ...);
static PFN_GLOG oGameLog1, oGameLog2;
static int g_gameLogs;
static void game_log(const char *tag, const char *fmt, va_list ap)
{
    char b[600]; int n;
    if (!g_log || g_gameLogs > 4000 || !fmt) return;
    vsnprintf(b, sizeof b, fmt, ap); b[sizeof b - 1] = 0;
    n = (int)strlen(b);
    while (n > 0 && (b[n - 1] == 10 || b[n - 1] == 13)) b[--n] = 0;
    if (!n) return;
    g_gameLogs++;
    logf_("[juego%s] %s", tag, b);
}
static void __cdecl hkGameLog1(const char *fmt, ...)
{
    char b[1024]; va_list ap;
    va_start(ap, fmt); game_log("", fmt, ap); va_end(ap);
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt ? fmt : "", ap); va_end(ap); b[sizeof b - 1] = 0;
    oGameLog1("%s", b);
}
static void __cdecl hkGameLog2(const char *fmt, ...)
{
    char b[1024]; va_list ap;
    va_start(ap, fmt); game_log("2", fmt, ap); va_end(ap);
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt ? fmt : "", ap); va_end(ap); b[sizeof b - 1] = 0;
    oGameLog2("%s", b);
}

/* Comprobaciones internas del juego (asserts): 0x497330(archivo, linea, expresion, mensaje, &ignorar) */
typedef char (__cdecl *PFN_ASSERT)(const char *, int, const char *, const char *, char *);
static PFN_ASSERT oAssert;
static int g_assertLogs;
static char __cdecl hkAssert(const char *file, int line, const char *expr, const char *msg, char *ign)
{
    if (g_assertLogs < 1500) {
        const char *f = file ? strrchr(file, 92) : NULL;
        g_assertLogs++;
        logf_("[aserto] %s:%d  %s  %s", f ? f + 1 : (file ? file : "?"), line,
              expr && !IsBadReadPtr(expr, 1) ? expr : "", msg && !IsBadReadPtr(msg, 1) ? msg : "");
    }
    return oAssert(file, line, expr, msg, ign);
}
/* 0x61d7c0 aparecer actor en el mundo: char f(actor, int) */
static char __cdecl hkSpawn(void *actor, int fl)
{
    char r = oSpawn(actor, fl);
    logf_("aparecer actor %p (%d) -> %d [desde %p]", actor, fl, r, __builtin_return_address(0));
    return r;
}

/* 0x56df90 teletransportar personaje (thiscall: posicion, orientacion, opcion): diagnostico */
typedef void (__fastcall *PFN_TELE)(void *, void *, float *, void *, int);
static PFN_TELE oTele;
static int g_teleLogs;
static void __fastcall hkTele(void *self, void *unused, float *pos, void *ori, int f)
{
    if (g_teleLogs < 200 && pos && !IsBadReadPtr(pos, 12)) {
        g_teleLogs++;
        logf_("teletransporte personaje %p a (%.1f, %.1f, %.1f) [desde %p, %p]", self, pos[0], pos[1], pos[2],
              __builtin_return_address(0), *(void **)((BYTE *)__builtin_frame_address(0) + 4));
    }
    oTele(self, unused, pos, ori, f);
}

/* Diagnostico del equipo inicial: 0x5194a0 = cargar sistema de armas/inventario desde datos
 * (thiscall, arg flujo). Se registra quien lo llama (pila). */
static void log_stack(const char *what, void *self)
{
    DWORD *sp = (DWORD *)__builtin_frame_address(0), i, n = 0;
    char buf[400]; int len = snprintf(buf, sizeof buf, "%s %p pila:", what, self);
    for (i = 0; i < 200 && n < 10 && !IsBadReadPtr(sp + i, 4); i++)
        if (sp[i] > 0x401000 && sp[i] < 0x6e0000 && len < (int)sizeof buf - 12) { len += snprintf(buf + len, sizeof buf - len, " %08lx", sp[i]); n++; }
    logf_("%s (modo %lu)", buf, *(DWORD *)ADDR_MODE_CURRENT);
}
/* 0x5b7640 = reproducir frase del jugador (cdecl: frase, entidad, forzar). Diagnostico: quien la
 * pide (el muro invisible del coop dice "I think I should wait here"). */
typedef void (__cdecl *PFN_PSPEECH)(int, int, int);
static PFN_PSPEECH oPSpeech;
static int g_psLogs;
static void __cdecl hkPSpeech(int id, int ent, int force)
{
    if (g_psLogs < 40) {
        char what[96];
        g_psLogs++;
        snprintf(what, sizeof what, "frase del jugador %d (forzar %d) para", id, force & 0xff);
        log_stack(what, (void *)ent);
    }
    oPSpeech(id, ent, force);
}
/* 0x512020 = Inventory::Add(tipo, cantidad, municion) (thiscall, ret 0xc). */
typedef void (__fastcall *PFN_IADD)(void *, void *, int, int, int);
static PFN_IADD oIAdd;
static int g_iaLogs, g_iaSkipped;
static void __fastcall hkIAdd(void *self, void *unused, int type, int num, int ammo)
{
    DWORD *sp = (DWORD *)__builtin_frame_address(0), i, skip = 0;
    static const DWORD known[] = {0x543a21, 0x546568, 0x54658d, 0x5465a1, 0x510d0e};
    for (i = 0; i < 24 && !skip && !IsBadReadPtr(sp + i, 4); i++) {
        int k;
        for (k = 0; k < 5; k++) if (sp[i] == known[k]) skip = 1;
    }
    if (skip) g_iaSkipped++;
    else if (g_iaLogs < 400) {
        char what[96];
        g_iaLogs++;
        snprintf(what, sizeof what, "inventario +item %d x%d (mun %d) [omitidos %d] en", type, num, ammo, g_iaSkipped);
        log_stack(what, self);
    }
    oIAdd(self, unused, type, num, ammo);
}

/* ---- Diagnostico de crashes: direccion y pila (solo con Log=1) ---- */
static LONG CALLBACK crash_handler(EXCEPTION_POINTERS *ep)
{
    static int done;
    DWORD *sp, i, n = 0;
    char buf[1024];
    int len;
    if (done || ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    if ((DWORD)ep->ExceptionRecord->ExceptionAddress < 0x401000 || (DWORD)ep->ExceptionRecord->ExceptionAddress > 0x6f0000)
        return EXCEPTION_CONTINUE_SEARCH;
    done = 1;
    logf_("CRASH en %p (lee/escribe %08lx), modo %lu, eax=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx",
          ep->ExceptionRecord->ExceptionAddress, (DWORD)ep->ExceptionRecord->ExceptionInformation[1],
          *(DWORD *)ADDR_MODE_CURRENT, ep->ContextRecord->Eax, ep->ContextRecord->Ecx, ep->ContextRecord->Edx,
          ep->ContextRecord->Esi, ep->ContextRecord->Edi);
    sp = (DWORD *)ep->ContextRecord->Esp;
    len = snprintf(buf, sizeof buf, "pila:");
    for (i = 0; i < 400 && n < 24 && !IsBadReadPtr(sp + i, 4); i++)
        if (sp[i] > 0x401000 && sp[i] < 0x6e0000 && len < (int)sizeof buf - 12) {
            len += snprintf(buf + len, sizeof buf - len, " %08lx", sp[i]); n++;
        }
    logf_("%s", buf);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ---- Tecla para activar/desactivar el coop ---- */
/* F8 (con Log=1): punto de parada por hardware sobre la coordenada Z de cada jugador (anfitrion).
 * Cada escritura se cuenta por "firma" (instruccion + direcciones de retorno de la pila); al
 * desactivar se vuelcan en el registro. Sirve para ver que codigo frena al jugador en el muro. */
typedef struct { DWORD sig[7]; int n; float last; int slot; } WPSIG;
static WPSIG g_wp[96];
static const char *g_wpName[4];
static BYTE *volatile g_wpCarN, *volatile g_wpBodyN;   /* nodos del portador y del cuerpo durante una carga */
static volatile LONG g_wpOn, g_wpOver;
static LONG CALLBACK wp_handler(EXCEPTION_POINTERS *ep)
{
    CONTEXT *c = ep->ContextRecord;
    DWORD sig[7] = {0}, *sp, i, k = 1;
    int j;
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(c->Dr6 & 0xf) || !g_wpOn) return EXCEPTION_CONTINUE_SEARCH;
    int hit = 0;
    sig[0] = c->Eip;
    for (hit = 0; hit < 4 && !(c->Dr6 & (1u << hit)); hit++) ;
    sp = (DWORD *)c->Esp;
    for (i = 0; i < 96 && k < 7 && !IsBadReadPtr(sp + i, 4); i++)
        if (sp[i] > 0x401000 && sp[i] < 0x6b0000) sig[k++] = sp[i];
    for (j = 0; j < 96; j++) {
        if (!g_wp[j].n) { memcpy(g_wp[j].sig, sig, sizeof sig); g_wp[j].n = 1; g_wp[j].slot = hit; break; }
        if (g_wp[j].slot == hit && !memcmp(g_wp[j].sig, sig, sizeof sig)) { g_wp[j].n++; break; }
    }
    if (j == 96) g_wpOver++;
    else {
        int b;
        for (b = 0; b < 4; b++) if (c->Dr6 & (1u << b)) {
            DWORD addr = b == 0 ? c->Dr0 : b == 1 ? c->Dr1 : b == 2 ? c->Dr2 : c->Dr3;
            if (!IsBadReadPtr((void *)addr, 4)) g_wp[j].last = *(float *)addr;
        }
    }
    c->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void wp_set(int on)
{
    HANDLE th;
    CONTEXT c;
    int k, n = 0;
    if (!g_gameTid) { logf_("F8: hilo del juego desconocido"); return; }
    th = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, g_gameTid);
    if (!th) { logf_("F8: no se pudo abrir el hilo del juego"); return; }
    SuspendThread(th);
    memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    GetThreadContext(th, &c);
    c.Dr7 = 0; c.Dr0 = c.Dr1 = c.Dr2 = c.Dr3 = 0;
    if (on) g_wpName[0] = g_wpName[1] = g_wpName[2] = g_wpName[3] = "?";
    if (on && g_wpCarN && !IsBadReadPtr(g_wpCarN, 0x70)) {
        /* durante una carga: velocidad de movimiento del nodo del portador (+0x58 X, +0x60 Z),
         * su posicion Z (+0x10) y la velocidad X del nodo del cuerpo. El paso de fisica 0x634660
         * da por "en reposo" al nodo si +0x58/+0x60 estan a cero y no lo mueve. */
        DWORD a4[4]; static const char *nm[4] = {"portador vel X (+58)", "portador vel Z (+60)", "portador Z (+10)", "cuerpo vel X (+58)"};
        a4[0] = (DWORD)(g_wpCarN + 0x58); a4[1] = (DWORD)(g_wpCarN + 0x60); a4[2] = (DWORD)(g_wpCarN + 0x10);
        a4[3] = (g_wpBodyN && !IsBadReadPtr(g_wpBodyN, 0x70)) ? (DWORD)(g_wpBodyN + 0x58) : 0;
        c.Dr0 = a4[0]; c.Dr1 = a4[1]; c.Dr2 = a4[2]; c.Dr3 = a4[3];
        for (n = 0; n < 4; n++) if (a4[n]) {
            c.Dr7 |= (1u << (n * 2)) | (1u << (16 + n * 4)) | (3u << (18 + n * 4));
            g_wpName[n] = nm[n];
            logf_("F8: vigilando %s (%08lx, ahora %.3f)", nm[n], a4[n], *(float *)a4[n]);
        }
        on = 0;
    }
    if (on) {
        for (k = 0; k < 8 && n < 4; k++) {
            BYTE *a = (BYTE *)g_pActors[k], *vb, *node;
            DWORD addr;
            if (!a || IsBadReadPtr(a, 0x2e4) || *(DWORD *)a != 0x7197f8 || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
            vb = *(BYTE **)(a + 4);
            if (IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
            node = *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc);
            if (!node || IsBadReadPtr(node + 8, 12)) continue;
            {   /* exp169: del primer jugador se vigilan X (+8), Z (+0x10) y la velocidad X (+0x58) y Z (+0x60)
                 * de su nodo, para ver que lo frena contra un limite del nivel */
                static const int offs[4] = {8, 0x10, 0x58, 0x60};
                static const char *nm[4] = {"X de jugador (+8)", "Z de jugador (+10)", "vel X de jugador (+58)", "vel Z de jugador (+60)"};
                for (n = 0; n < 4; n++) {
                    addr = (DWORD)(node + offs[n]);
                    if (n == 0) c.Dr0 = addr; else if (n == 1) c.Dr1 = addr; else if (n == 2) c.Dr2 = addr; else c.Dr3 = addr;
                    c.Dr7 |= (1u << (n * 2)) | (1u << (16 + n * 4)) | (3u << (18 + n * 4));   /* local, escritura, 4 bytes */
                    g_wpName[n] = nm[n];
                    logf_("F8: vigilando %s del jugador %p (%08lx, ahora %.2f)", nm[n], a, addr, *(float *)addr);
                }
            }
            break;
        }
    }
    SetThreadContext(th, &c);
    ResumeThread(th);
    CloseHandle(th);
}
static void wp_dump(void)
{
    int j, done[96] = {0}, r;
    logf_("F8: escrituras de la Z de los jugadores (desbordadas %ld):", g_wpOver);
    for (r = 0; r < 96; r++) {
        int best = -1;
        for (j = 0; j < 96; j++) if (g_wp[j].n && !done[j] && (best < 0 || g_wp[j].n > g_wp[best].n)) best = j;
        if (best < 0) break;
        done[best] = 1;
        logf_("  %6d x  %08lx | %08lx %08lx %08lx %08lx %08lx %08lx  (%s, ultimo valor %.3f)", g_wp[best].n, g_wp[best].sig[0],
              g_wp[best].sig[1], g_wp[best].sig[2], g_wp[best].sig[3], g_wp[best].sig[4], g_wp[best].sig[5], g_wp[best].sig[6],
              g_wp[best].slot < 4 && g_wpName[g_wp[best].slot] ? g_wpName[g_wp[best].slot] : "?", g_wp[best].last);
    }
    memset(g_wp, 0, sizeof g_wp); g_wpOver = 0;
}

/* Muros del coop: planos invisibles enormes y finos (bandera 0x2000: chocan con jugadores y NPC)
 * que parten el mapa para que nadie se aleje de sus companeros (en Karlshorst: 259 m x 21 m x
 * 0,2 m en z = -111,8). La logica del coop los reactiva cada frame, asi que en coop en red se
 * quitan de la lista de candidatos de choque: 0x6308c0 es la funcion que anade cada objeto
 * dinamico (indice) a esa lista; se sustituye en sus 4 llamadas (push 0x6308c0). */
static int is_coop_wall(BYTE *o)
{
    float *b, dx, dy, dz, lng, thin;
    /* firma comun (Karlshorst: 259 m; Supply Raid: 37 m y 21,5 m): banderas exactas 0x6300 y
     * 0,2 m de grosor; los bordes normales del mapa no son objetos de esta lista.
     * exp135: tambien los cortos que tapan una entrada (U-Bahn: 4,3 m y 4 m, alto 4 y 6,6 m) */
    if (!o || IsBadReadPtr(o, 0x58) || (*(DWORD *)(o + 0x54) & 0xffff) != 0x6300) return 0;
    b = (float *)(o + 0x38);
    dx = b[1] - b[0]; dy = b[3] - b[2]; dz = b[5] - b[4];
    lng = dx > dz ? dx : dz; thin = dx < dz ? dx : dz;
    return lng >= 3.0f && thin <= 0.3f && dy >= 2.0f;
}
/* cuerpos que alguien esta cargando (coop en red): director y objeto de colision del cuerpo.
 * El "nodo" de un personaje es su objeto de colision dinamico (posicion en +8, banderas en +0x54). */
static void *g_carryDir[8];
static BYTE *g_carryColl[8], *g_carrySeen[8], *g_carryBody[8];
/* exp80: la prueba de solapamiento del movimiento (0x6302f0) solo ignora objetos con el bit 0x20
 * (sin colision) o 0x80 (muerto). El herido vivo no tiene ninguno cuando corre la fisica (el juego le
 * quita el 0x20 que le pone el mod), y el portador queda "dentro" de el sin poder moverse. Se le
 * vuelve a poner justo antes del paso de fisica y antes de mover al portador. */
static volatile LONG g_bodyLost;
/* exp81: al soltar a un herido vivo queda en la posicion del portador; se le sigue quitando la
 * colision mientras algun jugador este a menos de 1 m (o hasta que muera), como maximo 30 s */
static BYTE *g_relColl[8];
static DWORD g_relTime[8];
static int player_near(BYTE *bn, float r)
{
    int k;
    for (k = 0; k < 8; k++) {
        BYTE *a = (BYTE *)g_pActors[k], *vb, *n;
        float dx, dz;
        if (!a || IsBadReadPtr(a, 0x2e4) || *(DWORD *)a != 0x7197f8 || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
        vb = *(BYTE **)(a + 4);
        if (IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
        n = *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc);
        if (!n || IsBadReadPtr(n + 8, 12)) continue;
        dx = *(float *)(n + 8) - *(float *)(bn + 8); dz = *(float *)(n + 0x10) - *(float *)(bn + 0x10);
        if (dx * dx + dz * dz < r * r) return 1;
    }
    return 0;
}
static void carry_release(BYTE *bn)
{
    int c, f = -1;
    if (!bn) return;
    for (c = 0; c < 8; c++) if (g_relColl[c] == bn || (!g_relColl[c] && f < 0)) { f = c; if (g_relColl[c] == bn) break; }
    if (f >= 0) { g_relColl[f] = bn; g_relTime[f] = GetTickCount(); }
}
/* exp82: en la campana los heridos y muertos no chocan con el jugador (su nodo tiene el bit 0x20);
 * en red el herido vivo lo pierde. Cada paso de fisica se pone el 0x20 a todo personaje de la
 * lista de cuerpos cargables (0x75a380, tabla hash: {cubetas, cuenta}, cadena e[0]=personaje,
 * e[2]=siguiente) con salud <= 0 (personaje + desplazamiento + 0x30, como 0x5e69e0). */
static volatile LONG g_woundSet;
/* exp83: la prueba de solapamiento 0x6302f0 recorre otro grupo de objetos (0x75eaf0), piezas que
 * se mueven con la animacion; cada una guarda en +4 el id de su dueno (el que da vtabla+0x1c del
 * nodo). Las de heridos y muertos se ignoran (sin colision con los jugadores, como en la campana). */
static DWORD g_woundId[64];
static int g_woundN;
typedef DWORD (__fastcall *PFN_NODEID)(void *, void *);
static char __cdecl part_cb(BYTE *node, BYTE *cand)
{
    if (cand && !IsBadReadPtr(cand, 0x58) && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        DWORD id = *(DWORD *)(cand + 4);
        int i;
        for (i = 0; i < g_woundN; i++) if (g_woundId[i] == id) {
            static DWORD seen[32]; int q;
            for (q = 0; q < 32 && seen[q] && seen[q] != (DWORD)cand; q++) ;
            if (q < 32 && !seen[q]) {
                seen[q] = (DWORD)cand;
                if (g_log) logf_("pieza %p (vtabla %08lx, dueno %08lx, banderas %08lx) de un herido: ignorada al mover %p", cand, *(DWORD *)cand, id, *(DWORD *)(cand + 0x54), node);
            }
            return 1;
        }
    }
    {
        char r = ((char (__cdecl *)(BYTE *, BYTE *))0x62ef60)(node, cand);
        if (!r && g_log && cand && !IsBadReadPtr(cand, 0x58)) {
            /* lo que frena a un jugador: anotar cada objeto una vez (tipo, dueno, banderas, posicion) */
            int k, pl = 0;
            for (k = 0; k < 8 && !pl; k++) {
                BYTE *a = (BYTE *)g_pActors[k], *vb;
                if (!a || IsBadReadPtr(a, 0x2e4) || *(DWORD *)a != 0x7197f8 || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
                vb = *(BYTE **)(a + 4);
                if (!IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4) && *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc) == node) pl = 1;
            }
            if (pl) {
                static DWORD seen[64]; int q;
                for (q = 0; q < 64 && seen[q] && seen[q] != (DWORD)cand; q++) ;
                if (q < 64 && !seen[q]) {
                    seen[q] = (DWORD)cand;
                    logf_("jugador (nodo %p) frenado por la pieza %p: vtabla %08lx dueno %08lx banderas %08lx en (%.2f, %.2f, %.2f) caja (%.2f..%.2f, %.2f..%.2f, %.2f..%.2f)",
                          node, cand, *(DWORD *)cand, *(DWORD *)(cand + 4), *(DWORD *)(cand + 0x54),
                          *(float *)(cand + 8), *(float *)(cand + 0xc), *(float *)(cand + 0x10),
                          ((float *)(cand + 0x38))[0], ((float *)(cand + 0x38))[1], ((float *)(cand + 0x38))[2],
                          ((float *)(cand + 0x38))[3], ((float *)(cand + 0x38))[4], ((float *)(cand + 0x38))[5]);
                }
            }
        }
        return r;
    }
}
static void wounded_nocoll(void)
{
    BYTE **bk;
    DWORD cnt, i;
    if (*(DWORD *)ADDR_MODE_CURRENT != MODE_COOP_NET) return;
    if (IsBadReadPtr((void *)0x75a380, 8)) return;
    bk = *(BYTE ***)0x75a380; cnt = *(DWORD *)0x75a384;
    g_woundN = 0;
    if (!bk || cnt > 4096 || IsBadReadPtr(bk, cnt * 4)) return;
    for (i = 0; i < cnt; i++) {
        BYTE *e = bk[i];
        int guard = 0;
        while (e && guard++ < 256 && !IsBadReadPtr(e, 12)) {
            BYTE *a = *(BYTE **)e, *vb, *n;
            e = *(BYTE **)(e + 8);
            if (!a || IsBadReadPtr(a, 8) || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
            vb = *(BYTE **)(a + 4);
            if (IsBadReadPtr(a + *(int *)(vb + 8) + 0x10, 0x24)) continue;
            if (*(float *)(a + *(int *)(vb + 8) + 0x30) > 0.f) continue;
            n = *(BYTE **)(a + *(int *)(vb + 8) + 0x10);
            if (!n || IsBadWritePtr(n + 0x54, 4)) continue;
            if (g_woundN < 64 && !IsBadReadPtr(*(BYTE **)n, 0x20)) {
                DWORD id = ((PFN_NODEID)(*(DWORD **)n)[7])(n, NULL);
                static DWORD logged[32]; int q;
                g_woundId[g_woundN++] = id;
                for (q = 0; q < 32 && logged[q] && logged[q] != id; q++) ;
                if (q < 32 && !logged[q]) { logged[q] = id; if (g_log) logf_("herido/muerto %p (nodo %p, banderas %08lx): id de dueno %08lx", a, n, *(DWORD *)(n + 0x54), id); }
            }
            if (!(*(DWORD *)(n + 0x54) & 0xa0)) {
                static void *seen[32]; int q;
                *(DWORD *)(n + 0x54) |= 0x20; g_woundSet++;
                for (q = 0; q < 32 && seen[q] && seen[q] != a; q++) ;
                if (q < 32 && !seen[q]) { seen[q] = a; if (g_log) logf_("herido %p (nodo %p): sin colision con los jugadores, como en la campana", a, n); }
            }
        }
    }
}
static void carry_nocoll(void)
{
    int c;
    wounded_nocoll();
    for (c = 0; c < 8; c++) {
        BYTE *bn = g_carryColl[c];
        if (bn && !IsBadWritePtr(bn + 0x54, 4) && !(*(DWORD *)(bn + 0x54) & 0x20)) { *(DWORD *)(bn + 0x54) |= 0x20; g_bodyLost++; }
    }
    for (c = 0; c < 8; c++) {
        BYTE *bn = g_relColl[c];
        int k, carried = 0;
        if (!bn) continue;
        for (k = 0; k < 8; k++) if (g_carryColl[k] == bn) carried = 1;
        if (carried) { g_relColl[c] = NULL; continue; }
        if (IsBadWritePtr(bn, 0x58) || (*(DWORD *)(bn + 0x54) & 0x80) || GetTickCount() - g_relTime[c] > 30000 || !player_near(bn, 1.0f)) {
            if (g_log) logf_("cuerpo soltado %p: vuelve a tener colision", bn);
            g_relColl[c] = NULL; continue;
        }
        *(DWORD *)(bn + 0x54) |= 0x20;
    }
}
typedef void *(__fastcall *PFN_PHYSGET)(void *, void *, int);
static int __cdecl wall_cb(int idx)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
        BYTE *o = (BYTE *)((PFN_PHYSGET)0x635ad0)((void *)0x75eae0, NULL, idx & 0xffff);
        int c;
        for (c = 0; c < 8; c++) if (o && g_carryColl[c] == o) {
            int k;
            for (k = 0; k < 8 && g_carrySeen[k] && g_carrySeen[k] != o; k++) ;
            if (k < 8 && !g_carrySeen[k]) { g_carrySeen[k] = o; logf_("colision del cuerpo cargado ignorada: objeto %p (banderas %08lx)", o, *(DWORD *)(o + 0x54)); }
            return *(int *)0x819490 < 0x80;
        }
        if (is_coop_wall(o)) {
            int k;
            for (k = 0; k < 16 && g_wallSeen[k] && g_wallSeen[k] != o; k++) ;
            if (k < 16 && !g_wallSeen[k]) {
                float *b = (float *)(o + 0x38);
                g_wallSeen[k] = o;
                logf_("muro del coop ignorado: objeto %p (id %08lx) caja (%.1f..%.1f, %.1f..%.1f, %.1f..%.1f)", o, *(DWORD *)(o + 4),
                      b[0], b[1], b[2], b[3], b[4], b[5]);
            }
            return *(int *)0x819490 < 0x80;
        }
    }
    return ((int (__cdecl *)(int))0x6308c0)(idx);
}
static void patch_push(DWORD at, DWORD expect, void *fn)
{
    BYTE *p = (BYTE *)at;
    DWORD old;
    if (IsBadReadPtr(p, 5) || p[0] != 0x68 || *(DWORD *)(p + 1) != expect) { logf_("ERROR: push inesperado en %08lx", at); return; }
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)(p + 1) = (DWORD)fn;
    VirtualProtect(p, 5, old, &old);
}

/* 0x633c50 = resolver colisiones de un cuerpo (cdecl). Al juntar candidatos deja la caja de la
 * consulta en 0x819040 (x min/max, y min/max, z min/max), los objetos dinamicos en 0x819060
 * (cuenta 0x819490) y las piezas estaticas en 0x819268 (cuenta 0x819494; caja en +0x38).
 * Diagnostico del muro de coop: mientras F7 este activo, se anota cada candidato nuevo cuya
 * consulta cruce la Z de F7 (la del jugador al activarlo). */
typedef int (__cdecl *PFN_COLL)(void *);
static PFN_COLL oColl;
static volatile LONG g_collOn;
static float g_collZ;
static void *g_collSeen[256];
static volatile LONG g_phMovesC;
static int __cdecl hkColl(void *body)
{
    int r, car = body && body == (void *)g_wpCarN;
    float p0[3], d0[3];
    DWORD f0 = 0;
    if (car) { carry_nocoll(); g_phMovesC++; memcpy(p0, (BYTE *)body + 8, 12); memcpy(d0, (BYTE *)body + 0x7c, 12); f0 = *(DWORD *)((BYTE *)body + 0x54); }
    r = oColl(body);
    if (car && g_log) {
        /* exp79: el portador pide moverse (desplazamiento +0x7c) pero la posicion no cambia: anotar
         * contra que choca (candidatos dinamicos 0x819060 y piezas estaticas 0x819268) */
        BYTE *b = (BYTE *)body;
        float dd = d0[0] * d0[0] + d0[2] * d0[2];
        static DWORD last; static int lines;
        if (dd > 1e-6f && !memcmp(p0, b + 8, 12) && GetTickCount() - last >= 500 && lines < 60) {
            int i, n = *(int *)0x819490, ns = *(int *)0x819494;
            last = GetTickCount(); lines++;
            logf_("bloqueado: portador nodo %p en (%.2f, %.2f, %.2f) desplazamiento (%.4f, %.4f, %.4f) banderas %08lx -> %08lx, %d dinamicos, %d estaticos, devuelve %d",
                  b, p0[0], p0[1], p0[2], d0[0], d0[1], d0[2], f0, *(DWORD *)(b + 0x54), n, ns, r);
            if (n > 16) n = 16;
            for (i = 0; i < n; i++) {
                BYTE *o = *(BYTE **)(0x819060 + i * 4);
                int c, own = -1;
                if (!o || IsBadReadPtr(o, 0x60)) { logf_("  dinamico %d: %p (no legible)", i, o); continue; }
                for (c = 0; c < 8; c++) if (g_carryColl[c] == o) own = c;
                logf_("  dinamico %d: %p vtabla %08lx tipo %08lx banderas %08lx en (%.2f, %.2f, %.2f)%s%s", i, o, *(DWORD *)o, *(DWORD *)(o + 4),
                      *(DWORD *)(o + 0x54), *(float *)(o + 8), *(float *)(o + 0xc), *(float *)(o + 0x10),
                      o == b ? " = el portador" : "", own >= 0 ? " = NODO DEL CUERPO CARGADO" : "");
            }
            if (ns > 8) ns = 8;
            for (i = 0; i < ns; i++) {
                BYTE *o = *(BYTE **)(0x819268 + i * 4);
                if (!o || IsBadReadPtr(o, 0x50)) continue;
                logf_("  estatico %d: %p vtabla %08lx caja (%.1f..%.1f, %.1f..%.1f, %.1f..%.1f)", i, o, *(DWORD *)o,
                      ((float *)(o + 0x38))[0], ((float *)(o + 0x38))[1], ((float *)(o + 0x38))[2], ((float *)(o + 0x38))[3],
                      ((float *)(o + 0x38))[4], ((float *)(o + 0x38))[5]);
            }
        }
    }
    if (g_collOn) {
        float *q = (float *)0x819040;
        int hit = 0, pk, any = 0;
        for (pk = 0; pk < 8 && !hit; pk++) {   /* consulta de un jugador: su posicion cae dentro de la caja */
            BYTE *p = (BYTE *)g_pActors[pk], *vb, *node;
            float x, z;
            if (!p || IsBadReadPtr(p, 0x2e4) || *(DWORD *)p != 0x7197f8 || IsBadReadPtr(*(BYTE **)(p + 4), 12)) continue;
            vb = *(BYTE **)(p + 4);
            if (IsBadReadPtr(p + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
            node = *(BYTE **)(p + 4 + *(int *)(vb + 8) + 0xc);
            if (!node || IsBadReadPtr(node + 8, 12)) continue;
            any = 1;
            x = *(float *)(node + 8); z = *(float *)(node + 0x10);
            if (x >= q[0] - 0.5f && x <= q[1] + 0.5f && z >= q[4] - 0.5f && z <= q[5] + 0.5f) hit = 1;
        }
        (void)g_collZ;
        /* exp134: en el cliente no hay personajes del servidor: se anotan los objetos dinamicos de todas
         * las consultas (los muros son dinamicos), sin las piezas estaticas */
        if (!any) hit = 2;
        if (hit) {
            int i, n;
            n = hit == 2 ? 0 : *(int *)0x819494; if (n > 128) n = 128;
            for (i = 0; i < n; i++) {
                BYTE *o = *(BYTE **)(0x819268 + i * 4);
                int k;
                if (!o || IsBadReadPtr(o, 0x50)) continue;
                for (k = 0; k < 256 && g_collSeen[k] && g_collSeen[k] != o; k++) ;
                if (k == 256 || g_collSeen[k]) continue;
                g_collSeen[k] = o;
                logf_("F7: pieza estatica %p (vtabla %08lx) caja (%.1f..%.1f, %.1f..%.1f, %.1f..%.1f) [cuerpo %p]", o, *(DWORD *)o,
                      ((float *)(o + 0x38))[0], ((float *)(o + 0x38))[1], ((float *)(o + 0x38))[2], ((float *)(o + 0x38))[3],
                      ((float *)(o + 0x38))[4], ((float *)(o + 0x38))[5], body);
            }
            n = *(int *)0x819490; if (n > 128) n = 128;
            for (i = 0; i < n; i++) {
                BYTE *o = *(BYTE **)(0x819060 + i * 4);
                int k;
                if (!o || IsBadReadPtr(o, 0x58)) continue;
                for (k = 0; k < 256 && g_collSeen[k] && g_collSeen[k] != o; k++) ;
                if (k == 256 || g_collSeen[k]) continue;
                g_collSeen[k] = o;
                logf_("F7: objeto dinamico %p (vtabla %08lx, id %08lx, banderas %08lx) caja (%.1f..%.1f, %.1f..%.1f, %.1f..%.1f) [cuerpo %p, banderas %08lx, en (%.1f, %.1f, %.1f)]%s",
                      o, *(DWORD *)o, *(DWORD *)(o + 4), *(DWORD *)(o + 0x54),
                      ((float *)(o + 0x38))[0], ((float *)(o + 0x38))[1], ((float *)(o + 0x38))[2], ((float *)(o + 0x38))[3],
                      ((float *)(o + 0x38))[4], ((float *)(o + 0x38))[5], body,
                      body && !IsBadReadPtr((BYTE *)body + 0x54, 4) ? *(DWORD *)((BYTE *)body + 0x54) : 0,
                      body ? *(float *)((BYTE *)body + 8) : 0.f, body ? *(float *)((BYTE *)body + 0xc) : 0.f, body ? *(float *)((BYTE *)body + 0x10) : 0.f,
                      is_coop_wall(o) ? " (muro del coop: se ignora)" : "");
            }
        }
    }
    return r;
}

/* F6 (con Log=1): diagnostico de "cargar cuerpo". 0x5e69e0 busca el cuerpo cargable mas cercano
 * (salud <= 0, no marcado, tipo de 0x553570: 0xf cadaver / 0x1c companero herido, velocidad
 * <= 0,05, a menos de 2 m, sitio en el inventario). Se anota cada candidato que llega a 0x553570
 * y el resultado de la busqueda. */
static volatile LONG g_carryDiag;
static int g_carryLogs;
typedef int (__fastcall *PFN_BODYTYPE)(void *, void *);
static PFN_BODYTYPE oBodyType;
static int __fastcall hkBodyType(void *h, void *unused)
{
    int r = oBodyType(h, unused);
    if (g_carryDiag && g_carryLogs < 300 && __builtin_return_address(0) == (void *)0x5e6a92 && h && !IsBadReadPtr(h, 0x40)) {
        BYTE *b = (BYTE *)h;
        float *v = (float *)(b + 0x34);
        WORD cls = 0;
        if (!IsBadReadPtr(*(BYTE **)(b + 4), 8)) cls = *(WORD *)(*(int *)(*(BYTE **)(b + 4) + 4) + b + 0xc);
        g_carryLogs++;
        logf_("F6: cuerpo %p clase %04x cargado %d -> tipo %d, velocidad %.3f", h, cls, b[0x26], r, sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
    }
    return r;
}
/* 0x5f9b80 = actualizar el director de cadaveres (cargar un cuerpo): estado en +0x14 (1-3 levantar,
 * 4 decidir, 5/6 cargando, 7/8 soltar, 9...), animacion pedida en +0x18, "paso terminado" en
 * +0xc, temporizador en +0x20, portador en +0x4 y cuerpo en +0x10. Diagnostico: cada cambio. */
/* entidad por GUID (lista 0x75a378) y su objeto de colision ("nodo") */
typedef BYTE *(__fastcall *PFN_ENTGUID)(void *, void *, long, int);
static BYTE *ent_by_guid(long g)
{
    BYTE *a;
    if (g == 0x3e7 || g == 0) return NULL;
    a = ((PFN_ENTGUID)0x464d00)((void *)0x75a378, NULL, g, 1);
    return (a && !IsBadReadPtr(a, 0x2e4)) ? a : NULL;
}
static BYTE *ent_node(BYTE *a)
{
    BYTE *vb, *n;
    if (!a || IsBadReadPtr(*(BYTE **)(a + 4), 12)) return NULL;
    vb = *(BYTE **)(a + 4);
    if (IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4)) return NULL;
    n = *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc);
    return (n && !IsBadReadPtr(n, 0x60)) ? n : NULL;
}
typedef void (__fastcall *PFN_DIRUPD)(void *, void *);
static PFN_DIRUPD oCorpseUpd;
/* Fisica de objetos dinamicos: 0x634af0 = paso (recorre los objetos y llama a 0x634660 si el nodo
 * no tiene el bit 0x20 ni el 0x800), 0x634660(nodo, dt) = integrar la velocidad, 0x633c50(nodo) =
 * moverlo con colisiones. Durante una carga se cuenta cuantas veces pasa el nodo del portador por
 * cada una y con que banderas (exp77, error 12). */
typedef void (__cdecl *PFN_PHSTEP)(void);
typedef void (__cdecl *PFN_PHINT)(BYTE *, float);
typedef void (__cdecl *PFN_PHMOVE)(BYTE *);
static PFN_PHSTEP oPhStep; static PFN_PHINT oPhInt;
static volatile LONG g_phSteps, g_phInts, g_phMoves, g_phRest, g_phOther;
static float g_phSmp[16];   /* muestra de una llamada que no movio ni dejo en reposo */
static DWORD g_phStepOr, g_phStepAnd = 0xffffffff, g_phIntOr, g_phIntAnd = 0xffffffff;
static void __cdecl hkPhStep(void)
{
    BYTE *n = g_wpCarN;
    carry_nocoll();
    tank_scan();
    if (n && !IsBadReadPtr(n + 0x54, 4)) { DWORD f = *(DWORD *)(n + 0x54); g_phSteps++; g_phStepOr |= f; g_phStepAnd &= f; }
    oPhStep();
}
static void __cdecl hkPhInt(BYTE *n, float dt)
{
    LONG m0 = g_phMovesC;
    float v0[6];
    int car = n && n == g_wpCarN;
    if (car) { DWORD f = *(DWORD *)(n + 0x54); g_phInts++; g_phIntOr |= f; g_phIntAnd &= f; memcpy(v0, n + 0x58, sizeof v0); }
    oPhInt(n, dt);
    if (car) {
        if (g_phMovesC != m0) g_phMoves++;
        else if (*(float *)(n + 0x58) == 0.f && *(float *)(n + 0x60) == 0.f) {
            g_phRest++;
            if (!g_phOther) {   /* muestra: velocidad antes (6), normal +0x70 (3), +0x50, banderas, dt */
                memcpy(g_phSmp, v0, sizeof v0); memcpy(g_phSmp + 6, n + 0x70, 12);
                *(DWORD *)(g_phSmp + 9) = *(DWORD *)(n + 0x50); *(DWORD *)(g_phSmp + 10) = *(DWORD *)(n + 0x54); g_phSmp[11] = dt;
            }
        } else {
            if (!g_phOther) {
                memcpy(g_phSmp, v0, sizeof v0); memcpy(g_phSmp + 6, n + 0x70, 12);
                *(DWORD *)(g_phSmp + 9) = *(DWORD *)(n + 0x50); *(DWORD *)(g_phSmp + 10) = *(DWORD *)(n + 0x54); g_phSmp[11] = dt;
                memcpy(g_phSmp + 12, n + 0x58, 12);
            }
            g_phOther++;
        }
    }
}
/* exp87 (Supply Raid, error 29): 0x5f4d00/0x5f4d50 = nodo de recorrido de vehiculo por indice
 * (tabla 0x7e2598, cuenta 0x7e2590). Al destruir el tanque se pide un indice que no existe
 * ("Call to GetNode with invalid reference"). Se anota indice, cuenta y quien lo pide. */
typedef void *(__cdecl *PFN_TRKNODE)(DWORD);
static PFN_TRKNODE oTrkNode1, oTrkNode2;
static void trk_log(int which, DWORD idx, DWORD *sp)
{
    static int n;
    static DWORD lastCnt = 0xffffffff;
    DWORD i, k = 0, r[6] = {0};
    if (g_log && *(DWORD *)0x7e2590 != lastCnt) {
        lastCnt = *(DWORD *)0x7e2590;
        logf_("recorridos de vehiculo: hay %lu nodos (modo %lu, mision %s)", lastCnt, *(DWORD *)ADDR_MODE_CURRENT,
              *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET ? "coop en red" : "otra");
    }
    if (!g_log || n >= 40 || (idx & 0xffff) < *(DWORD *)0x7e2590) return;
    n++;
    for (i = 0; i < 64 && k < 6 && !IsBadReadPtr(sp + i, 4); i++) if (sp[i] > 0x401000 && sp[i] < 0x6b0000) r[k++] = sp[i];
    logf_("recorrido de vehiculo: nodo %lu pedido (%d), solo hay %lu nodos | pila %08lx %08lx %08lx %08lx %08lx %08lx",
          idx & 0xffff, which, *(DWORD *)0x7e2590, r[0], r[1], r[2], r[3], r[4], r[5]);
}
static void *__cdecl hkTrkNode1(DWORD idx) { trk_log(1, idx, (DWORD *)__builtin_frame_address(0)); return oTrkNode1(idx); }
static void *__cdecl hkTrkNode2(DWORD idx) { trk_log(2, idx, (DWORD *)__builtin_frame_address(0)); return oTrkNode2(idx); }
static int g_dirLogs;
static void __fastcall hkCorpseUpd(void *d, void *unused)
{
    BYTE *b = (BYTE *)d;
    long st0 = 0, an0 = 0; BYTE f0 = 0;
    if (b && !IsBadReadPtr(b, 0x24)) { st0 = *(long *)(b + 0x14); an0 = *(long *)(b + 0x18); f0 = b[0xc]; }
    /* levantar a un herido vivo: el aviso de "paso terminado" (0x5f9120) lo manda la animacion del
     * portador, que en red no se reproduce; el director espera 3 s, se salta el paso 5 (subirlo al
     * hombro) y el jugador queda congelado. En coop en red se da el aviso a los 2 s como respaldo (el
     * en un jugador llega a los 0,66 s; antes de 3 s para no saltarse el paso 5). */
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && b && !IsBadWritePtr(b, 0x24)
        && st0 >= 1 && st0 <= 3 && !f0 && *(float *)(b + 0x20) >= 2.0f) {
        b[0xc] = 1; b[0x1e] = 0;
        if (g_log && g_dirLogs < 300) { g_dirLogs++; logf_("director de cadaver %p: aviso de paso %ld dado por el mod (%.2f s)", d, st0, *(float *)(b + 0x20)); }
    }
    oCorpseUpd(d, unused);
    if (b && !IsBadReadPtr(b, 0x24)) {
        long st = *(long *)(b + 0x14);
        BYTE *body = ent_by_guid(*(long *)(b + 4)), *car = ent_by_guid(*(long *)(b + 0x10));
        BYTE *bn = ent_node(body), *cn = ent_node(car);
        int k, slot = -1;
        for (k = 0; k < 8; k++) if (g_carryDir[k] == d) slot = k;
        if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && st >= 1 && st <= 8 && bn) {
            if (slot < 0) for (k = 0; k < 8; k++) if (!g_carryDir[k]) { slot = k; break; }
            if (slot >= 0 && g_carryColl[slot] != bn) {
                g_carryDir[slot] = d; g_carryColl[slot] = bn; g_carryBody[slot] = body;
                logf_("director de cadaver %p: cuerpo %p sin colision (objeto %p, banderas %08lx -> %08lx)", d, body, bn,
                      *(DWORD *)(bn + 0x54), *(DWORD *)(bn + 0x54) | 0x20);
            }
            /* en un jugador el herido ya tiene el bit 0x20 (sin colision); en red no, y el portador
             * queda dentro de un objeto solido sin poder moverse. Se deja puesto al soltarlo, como
             * en un jugador. */
            if (slot >= 0 && !IsBadWritePtr(bn + 0x54, 4)) *(DWORD *)(bn + 0x54) |= 0x20;
        } else if (slot >= 0) {
            logf_("director de cadaver %p: cuerpo soltado", d);
            carry_release(g_carryColl[slot]);
            g_carryDir[slot] = NULL; g_carryColl[slot] = NULL; g_carryBody[slot] = NULL;
            for (k = 0; k < 8; k++) g_carrySeen[k] = NULL;
            g_wpCarN = g_wpBodyN = NULL;
        }
        if (st >= 1 && st <= 8) { g_wpCarN = cn; g_wpBodyN = bn; }
        if (g_log && st == 6 && *(float *)(b + 0x20) >= 1.0f) {
            /* volcado unico por carga, 1 s despues de tener el cuerpo en el hombro, para comparar
             * herido vivo (portador congelado) con cadaver (camina) y con un jugador */
            static void *dumped[8];
            int q, seen = 0;
            for (q = 0; q < 8; q++) if (dumped[q] == d) seen = 1;
            if (!seen) {
                for (q = 0; q < 7; q++) dumped[q] = dumped[q + 1];
                dumped[7] = d;
                logf_("=== carga: volcado en el paso 6 (modo %lu, director %p) ===", *(DWORD *)ADDR_MODE_CURRENT, d);
                dump_block("director", b, 0x40);
                if (car) dump_block("portador", car, 0x340);
                if (cn) dump_block("portador-nodo", cn, 0x80);
                if (body) dump_block("cuerpo", body, 0x340);
                if (bn) dump_block("cuerpo-nodo", bn, 0x80);
            }
        }
        if (g_log && st != 0) {
            static DWORD last;
            static int lines;
            DWORD now = GetTickCount();
            if (now - last >= 500 && lines < 3000) {
                last = now; lines++;
                logf_("cargar: estado %ld t=%.2f | portador %p en (%.2f, %.2f, %.2f) vel (%.2f, %.2f, %.2f) control %lx anim %lx col %08lx | cuerpo %p en (%.2f, %.2f, %.2f) control %lx anim %lx col %08lx cargado-por %lx | nodo-vel portador (%.2f, %.2f, %.2f) | fisica: pasos %ld (banderas or %05lx and %05lx) integrar %ld (or %05lx and %05lx) mover %ld reposo %ld otro %ld cuerpo-sin-0x20 %ld heridos-0x20 %ld [muestra v(%.2f %.2f %.2f | %.2f %.2f %.2f) n(%.2f %.2f %.2f) +50 %08lx band %05lx dt %.4f -> v(%.2f %.2f %.2f)]",
                      st, *(float *)(b + 0x20), car,
                      cn ? *(float *)(cn + 8) : 0.f, cn ? *(float *)(cn + 0xc) : 0.f, cn ? *(float *)(cn + 0x10) : 0.f,
                      car ? *(float *)(car + 0x194) : 0.f, car ? *(float *)(car + 0x198) : 0.f, car ? *(float *)(car + 0x19c) : 0.f,
                      car ? *(long *)(car + 0x128) : 0, car ? *(long *)(car + 0x124) : 0, cn ? *(long *)(cn + 0x54) : 0,
                      body, bn ? *(float *)(bn + 8) : 0.f, bn ? *(float *)(bn + 0xc) : 0.f, bn ? *(float *)(bn + 0x10) : 0.f,
                      body ? *(long *)(body + 0x128) : 0, body ? *(long *)(body + 0x124) : 0, bn ? *(long *)(bn + 0x54) : 0,
                      body ? *(long *)(body + 0x188) : 0,
                      cn ? *(float *)(cn + 0x58) : 0.f, cn ? *(float *)(cn + 0x5c) : 0.f, cn ? *(float *)(cn + 0x60) : 0.f,
                      g_phSteps, g_phStepOr, g_phStepAnd, g_phInts, g_phIntOr, g_phIntAnd, g_phMoves, g_phRest, g_phOther, g_bodyLost, g_woundSet,
                      g_phSmp[0], g_phSmp[1], g_phSmp[2], g_phSmp[3], g_phSmp[4], g_phSmp[5], g_phSmp[6], g_phSmp[7], g_phSmp[8],
                      *(DWORD *)(g_phSmp + 9), *(DWORD *)(g_phSmp + 10), g_phSmp[11], g_phSmp[12], g_phSmp[13], g_phSmp[14]);
                g_phSteps = g_phInts = g_phMoves = g_phRest = g_phOther = g_bodyLost = g_woundSet = 0; memset(g_phSmp, 0, sizeof g_phSmp); g_phStepOr = g_phIntOr = 0; g_phStepAnd = g_phIntAnd = 0xffffffff;
            }
        }
    }
    if (g_log && g_dirLogs < 300 && b && !IsBadReadPtr(b, 0x24) && (*(long *)(b + 0x14) != st0 || *(long *)(b + 0x18) != an0)) {
        g_dirLogs++;
        logf_("director de cadaver %p: estado %ld -> %ld, animacion %lx -> %lx (paso %d, tiempo %.2f, portador %lx, cuerpo %lx)",
              d, st0, *(long *)(b + 0x14), an0, *(long *)(b + 0x18), f0, *(float *)(b + 0x20), *(long *)(b + 4), *(long *)(b + 0x10));
    }
}
/* 0x552550 (NPC): mueve al personaje con la animacion. Solo en red (0x5525a9) guarda su posicion
 * en +0x240, marca +0x24c y cada cuadro lo vuelve a poner ahi: el herido queda anclado al suelo
 * aunque lo lleven al hombro. Para un cuerpo que se esta cargando se hace como en un jugador. */
static int g_npcCarried;
typedef void (__fastcall *PFN_NPCROOT)(void *, void *);
static PFN_NPCROOT oNpcRoot;
static char __cdecl npc_isnet(void)
{
    if (g_npcCarried) return 0;
    return ((PFN_ISNET)0x60d650)();
}
static void __fastcall hkNpcRoot(void *npc, void *unused)
{
    int k;
    g_npcCarried = 0;
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && npc)
        for (k = 0; k < 8; k++) if (g_carryBody[k] == (BYTE *)npc) g_npcCarried = 1;
    if (g_npcCarried && !IsBadWritePtr((BYTE *)npc + 0x24c, 1)) {
        static void *seen;
        if (seen != npc) { seen = npc; logf_("cuerpo cargado %p: se quita el anclaje de red (+0x24c=%d)", npc, *((BYTE *)npc + 0x24c)); }
        *((BYTE *)npc + 0x24c) = 0;
    }
    oNpcRoot(npc, unused);
    g_npcCarried = 0;
}
typedef void *(__fastcall *PFN_FINDBODY)(void *, void *, float *);
static PFN_FINDBODY oFindBody;
static void *__fastcall hkFindBody(void *mgr, void *unused, float *dist)
{
    void *r = oFindBody(mgr, unused, dist);
    if (g_carryDiag && g_carryLogs < 300) {
        static void *last = (void *)1;
        if (r != last) { g_carryLogs++; logf_("F6: busqueda de cuerpo -> %p", r); last = r; }
    }
    return r;
}

/* exp104: 0x5020c0 (vtabla +0x28 de los elementos del HUD) calcula la posicion en pantalla de un
 * elemento (+0x28.. y +0x38..) a partir de la del padre (+4) y de la propia, relativa al padre
 * (+0x18 x, +0x1c y, +0x20 ancho, +0x24 alto), y luego la de sus hijos (+8, cuantos +0xc). A los hijos
 * directos de la raiz se les suma el desplazamiento de [HUD] segun donde esten: abajo a la izquierda
 * (brujula) o abajo a la derecha (arma). */
/* exp113: el icono central de la rueda de objetos (vtabla 0x709f6c) dibuja la cantidad como texto en
 * x = su posicion en pantalla + su ancho (0x5081cc, +0x38/+0x40), pero los textos van en unidades de
 * pantalla completa: con pantalla ancha, al desplazar el icono el numero se va un 33 % mas lejos. Mientras
 * corre su +0x20 (0x508080) se le resta a +0x38 el excedente: desplazamiento * (1 - TextoEscalaX). */
static struct { BYTE *e; float dx; } g_wheelDx[8];
static void hud_wheel_dx(BYTE *e, float dx)
{
    int i;
    for (i = 0; i < 8 && g_wheelDx[i].e && g_wheelDx[i].e != e; i++) ;
    if (i < 8) { g_wheelDx[i].e = e; g_wheelDx[i].dx = dx; }
}
typedef char (__fastcall *PFN_WHEELUPD)(BYTE *, void *);
static PFN_WHEELUPD oWheelUpd;
static char __fastcall hkWheelUpd(BYTE *e, void *unused)
{
    float c = 0.f;
    char r;
    int i;
    for (i = 0; i < 8 && g_wheelDx[i].e; i++)
        if (g_wheelDx[i].e == e) { c = g_wheelDx[i].dx * (1.f - g_hudTextScale); break; }
    if (c == 0.f) return oWheelUpd(e, unused);
    *(float *)(e + 0x38) -= c;
    r = oWheelUpd(e, unused);
    *(float *)(e + 0x38) += c;
    return r;
}
/* exp118: avisos del multijugador. Todos los mensajes de consola llegan al HUD por 0x5633c0
 * (thiscall, msg; clases 0x8023/0x8024/0x8051, datos en msg+0x18: +0 tipo, 0..0x88). Segun el tipo
 * muestra un texto. Tipos 0x58-0x62: bonificaciones ("Silent Kill!", "Long Range Head Shot!"...);
 * 0x68-0x7a: bajas ("%s killed %s"...). En coop en red se descartan los tipos de [Online]
 * AvisosOcultos (vacio por defecto: en la campana estos avisos tambien se ven).
 * exp119: el sonido no lo pone el HUD sino 0x4ff660(tipo), que solo en red (0x4ff660 -> 0x60d650)
 * cambia la musica (0x426a20) por la pieza del aviso (tabla 0x708d00): por eso cada baja cortaba la
 * musica. En la campana no suena; en coop en red se le responde "no es en red" salvo con
 * [Online] SonidoAvisos=1. */
static BYTE g_msgHide[0x100];
/* exp121: musica. El gestor de musica dinamica (0x4a74c0: elige ambiente/combate y pone el siguiente
 * tema) sale sin hacer nada si la partida es en red (0x4a74cb), igual que la intensidad (0x4a72c0,
 * 0x4a72c3) y la tension (0x4a6fd0, 0x4a6fe8, ya cubierta como reloj de la mision): en el multijugador solo suena el tema inicial y al
 * acabarse queda en silencio, y nunca hay musica de combate. En coop en red se responde "no". */
static char __cdecl music_isnet(void)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET && g_campMusic) return 0;
    return ((char (__cdecl *)(void))0x60d650)();
}
/* g_msgSound: declarada arriba */
static char __cdecl msgsound_isnet(void)
{
    int coop = g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
    char r = coop && !g_msgSound ? 0 : ((char (__cdecl *)(void))0x60d650)();
    if (g_log) {
        static int n;
        if (n < 200) { n++; logf_("musica de aviso (0x4ff660): %s", r ? "suena" : "no suena"); }
    }
    return r;
}
typedef void (__fastcall *PFN_CONMSG)(void *, void *, BYTE *);
static PFN_CONMSG oConMsg;
static void msghide_parse(const char *v)
{
    memset(g_msgHide, 0, sizeof g_msgHide);
    while (*v && *v != ';') {   /* el ini puede traer un comentario detras */
        char *e;
        unsigned long a = strtoul(v, &e, 16), b = a;
        if (e == v) { v++; continue; }
        v = e;
        if (*v == '-') { b = strtoul(v + 1, &e, 16); v = e; }
        for (; a <= b && a < 0x100; a++) g_msgHide[a] = 1;
    }
}
static void __fastcall hkConMsg(void *hud, void *unused, BYTE *msg)
{
    if (msg && !IsBadReadPtr(msg, 0x1c)) {
        int coop = g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
        WORD cls = *(WORD *)(msg + 0x10);
        BYTE *d = *(BYTE **)(msg + 0x18);
        if ((cls == 0x8023 || cls == 0x8024 || cls == 0x8051) && d && !IsBadReadPtr(d, 8)) {
            WORD t = *(WORD *)d;
            int hide = coop && t < 0x100 && g_msgHide[t];
            if (coop && t == 0x1e && g_cutPend.dst) g_cutReplayAt = GetTickCount() + 9000;   /* respaldo: el anfitrion la relanza al aparecer */   /* exp125: empieza la partida */
            if (g_log) {
                static int n;
                if (n < 300) { n++; logf_("aviso de consola (%s): clase %04x tipo %02x dato %08lx%s", coop ? "coop en red" : "local", cls, t, *(DWORD *)(d + 4), hide ? " (oculto)" : ""); }
            }
            if (hide) return;
        }
    }
    oConMsg(hud, unused, msg);
}
/* exp123: 0x619720(id de cliente) hace aparecer (o pasa a espectador) al jugador de ese cliente; si
 * su personaje no existe todavia (0x464d00 en 0x75a4e4) le manda el error 0x72
 * SNIPE_TERMINATED_SERVER_CLIENT_NOT_IN_GAME y lo echa. Al pasar de mision el servidor lo llama para
 * los clientes "en partida" mientras el jugador 2 aun esta cargando el nivel: en coop en red se
 * espera (no se hace nada) hasta que su personaje exista. */
typedef char (__cdecl *PFN_CLSPAWN)(DWORD);
static PFN_CLSPAWN oClSpawn;
static char __cdecl hkClSpawn(DWORD id)
{
    if (g_online && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET &&
        !((void *(__thiscall *)(void *, DWORD, int))0x464d00)((void *)0x75a4e4, id, 1)) {
        static DWORD last;
        if (g_log && last != id) { last = id; logf_("servidor: el cliente %lu aun no tiene personaje; se espera en vez de echarlo (NOT_IN_GAME)", id); }
        return 0;
    }
    {
        char r = oClSpawn(id);
        if (r && id >= 1001) g_intro.p2 = 1;
        return r;
    }
}
/* exp122: mensajes que recibe el controlador de cinematicas del cliente (0x45a120, thiscall, msg) */
typedef char (__fastcall *PFN_CUTMSG)(BYTE *, void *, BYTE *);
static PFN_CUTMSG oCutMsg;
static char __fastcall hkCutMsg(BYTE *self, void *unused, BYTE *msg)
{
    char r;
    if (msg && !IsBadReadPtr(msg, 0x1c) && (*(WORD *)(msg + 0x10) == 0x20 || *(WORD *)(msg + 0x10) == 0x21)) g_cutHit = 1;
    r = oCutMsg(self, unused, msg);
    /* exp129: al empezar a mitad (msg 0x21 con tiempo) la imagen salta con 0x474ea0 (reloj +0x88) pero
     * la banda sonora (flujo +0x38) arranca desde 0: se mueve al mismo tiempo con 0x428e80(flujo, s) */
    if (msg && !IsBadReadPtr(msg, 0x1c) && *(WORD *)(msg + 0x10) == 0x21) {
        BYTE *d = *(BYTE **)(msg + 0x18), *c = self && !IsBadReadPtr(self + 0x5c, 4) ? *(BYTE **)(self + 0x5c) : NULL;
        if (d && !IsBadReadPtr(d, 8) && *(float *)(d + 4) > 0.5f && c && !IsBadReadPtr(c, 0x9c) && c[0x8c] && *(long *)(c + 0x38) != -1) {
            ((void (__cdecl *)(long, float))0x428e80)(*(long *)(c + 0x38), *(float *)(d + 4));   /* exp132: el reloj +0x88 aun no se actualizo */
            logf_("intro: banda sonora %ld movida a %.2f s (reloj %.2f)", *(long *)(c + 0x38), *(float *)(d + 4), *(float *)(c + 0x88));
        }
        if (c) { g_cutWatch = c; }
    }
    if (msg && !IsBadReadPtr(msg, 0x1c)) {
        WORD t = *(WORD *)(msg + 0x10);
        BYTE *d = *(BYTE **)(msg + 0x18);
        static int n;
        if (t >= 0x20 && t <= 0x24 && n < 100) {
            n++;
            /* exp128: audio. La cinematica (self+0x5c) arranca su banda sonora (0x474a63) si +0x8c y
             * no 0x789bd8: abre el flujo con 0x428cb0 (identificador en +0x38, -1 = fallo) */
            BYTE *c = self && !IsBadReadPtr(self + 0x5c, 4) ? *(BYTE **)(self + 0x5c) : NULL;
            int ok = c && !IsBadReadPtr(c, 0x9c);
            logf_("cinematica recibida [modo %lu]: msg %02x en %p indice %d t %.2f -> %d | banda sonora %d flujo %ld bloqueo %d sonando %d reproduciendo %d",
                  *(DWORD *)ADDR_MODE_CURRENT, t, self, d && !IsBadReadPtr(d, 8) ? *(WORD *)d : -1,
                  d && !IsBadReadPtr(d, 8) && t == 0x21 ? *(float *)(d + 4) : 0.f, r,
                  ok ? c[0x8c] : -1, ok ? *(long *)(c + 0x38) : -2L, *(BYTE *)0x789bd8, *(BYTE *)0x78a040, ok ? c[0x98] : -1);
        }
    }
    return r;
}
typedef void (__fastcall *PFN_HUDLAY)(BYTE *, void *);
static PFN_HUDLAY oHudLay;
static void __fastcall hkHudLay(BYTE *e, void *unused)
{
    BYTE *par = *(BYTE **)(e + 4);
    float *l = (float *)(e + 0x18), dx = 0.f, dy = 0.f, cx, cy;
    int g = 0;
    if (par && !*(BYTE **)(par + 4)) {
        cx = l[0] + l[2] * 0.5f; cy = l[1] + l[3] * 0.5f;
        /* el monitor de pulsaciones (0x70989c) va con la mira, no con el arma */
        if (cy > 0.6f && cy < 1.2f && *(DWORD *)e != 0x70989c) {
            if (cx < 0.45f) { g = 1; dx = g_hudOff[0]; dy = g_hudOff[1]; }
            else if (cx > 0.55f && cx < 1.2f) { g = 2; dx = g_hudOff[2]; dy = g_hudOff[3]; }
        }
        if (g_log) {
            static void *seen[160];
            int i;
            for (i = 0; i < 160 && seen[i] && seen[i] != e; i++) ;
            if (i < 160 && !seen[i]) {
                seen[i] = e;
                logf_("HUD: elemento %p vtabla %08lx en (%.3f, %.3f) tamano (%.3f, %.3f) -> %s", e, *(DWORD *)e,
                      l[0], l[1], l[2], l[3], g == 1 ? "grupo brujula" : g == 2 ? "grupo arma" : "-");
            }
        }
    }
    /* exp107: registro de los elementos que no son hijos directos de la raiz (minimapa y sus iconos) */
    if (g_log && par && *(BYTE **)(par + 4)) {
        static void *seen2[300];
        static int n2;
        int i;
        for (i = 0; i < n2 && seen2[i] != e; i++) ;
        if (i == n2 && n2 < 300) {
            seen2[n2++] = e;
            logf_("HUD: subelemento %p vtabla %08lx padre %p (vtabla %08lx) en (%.3f, %.3f) tamano (%.3f, %.3f)", e, *(DWORD *)e,
                  par, *(DWORD *)par, l[0], l[1], l[2], l[3]);
        }
    }
    if (par && !*(BYTE **)(par + 4)) {
        int k;
        for (k = 0; k < g_hudElemN; k++)
            if (g_hudElem[k].vt == *(DWORD *)e) { dx += g_hudElem[k].dx; dy += g_hudElem[k].dy; }
        if (l[2] == 0.f && l[3] == 0.f) dx *= g_hudTextScale;
        if (*(DWORD *)e == 0x709f6c) hud_wheel_dx(e, dx);
    }
    if (par && *(BYTE **)(par + 4)) {
        int k;
        for (k = 0; k < g_hudSubN; k++)
            if (g_hudSub[k].vt == *(DWORD *)e && (!g_hudSub[k].pvt || g_hudSub[k].pvt == *(DWORD *)par)) { dx += g_hudSub[k].dx; dy += g_hudSub[k].dy; }
    }
    /* exp138: iconos del mapa ampliado (hijos del minimapa a pantalla completa, salvo la imagen) */
    /* exp141: la posicion de la imagen no sirve (esta sin posicion en los dos modos). El minimapa guarda
     * su modo en +0xac: con 3 no gira con el jugador y usa el mapa con el norte arriba (0x50c239,
     * 0x50be6e), que es lo que hace el ampliado */
    if (par && *(DWORD *)par == 0x70a2dc && !IsBadReadPtr(par + 0xac, 4)) {
        static int lastMode = -99;
        int mode = *(int *)(par + 0xac), on = mode == 3;
        if (g_log && mode != lastMode) { lastMode = mode; logf_("minimapa: modo %d", mode); }
        if (on != g_bigMapOn) { g_bigMapOn = on; if (g_log) logf_("mapa ampliado %s", on ? "ABIERTO" : "cerrado"); }
    }
    if (par && *(DWORD *)par == 0x70a2dc && *(DWORD *)e != 0x70a250 && g_bigMapOn &&
        *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) { dx += g_bigIconDX; dy += g_bigIconDY; }
    if (*(DWORD *)e == 0x70a250 && par && *(DWORD *)par == 0x70a2dc && *(float *)(par + 0x30) > 1000.f &&
        *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET &&
        (g_bigMapSX != 1.f || g_bigMapSY != 1.f)) {
        float o[4];
        memcpy(o, l, sizeof o);
        l[0] -= o[2] * (g_bigMapSX - 1.f) * 0.5f; l[1] -= o[3] * (g_bigMapSY - 1.f) * 0.5f;
        l[2] *= g_bigMapSX; l[3] *= g_bigMapSY;
        l[0] += dx; l[1] += dy;
        oHudLay(e, unused);
        memcpy(l, o, sizeof o);
        if (g_log) {
            static float lw, lx;
            float *ab = (float *)(e + 0x28);
            if (ab[2] != lw || fabsf(ab[0] - lx) > 1.f) { lw = ab[2]; lx = ab[0]; logf_("mapa ampliado: imagen en (%.1f, %.1f) tamano (%.1f, %.1f), relativo (%.3f, %.3f)", ab[0], ab[1], ab[2], ab[3], o[0], o[1]); }
        }
    }
    else if (dx == 0.f && dy == 0.f) oHudLay(e, unused);
    else {
        l[0] += dx; l[1] += dy;
        oHudLay(e, unused);
        l[0] -= dx; l[1] -= dy;
    }
    /* exp126: minimapa ampliado (F1): rectangulos del minimapa (0x70a2dc), su imagen (0x70a250) y las
     * flechas de jugador (0x70a19c) cada vez que cambian */
    if (g_log && (*(DWORD *)e == 0x70a2dc || *(DWORD *)e == 0x70a250 || (*(DWORD *)e == 0x70a19c && e[0x14]))) {
        static struct { void *e; float r[8]; } last[12];
        static int nl, logs;
        float *a = (float *)(e + 0x18);
        int i;
        for (i = 0; i < nl && last[i].e != e; i++) ;
        if (i == nl && nl < 12) { last[i].e = e; nl++; }
        if (i < nl && logs < 400 && (fabsf(last[i].r[2] - a[2]) > 0.001f || fabsf(last[i].r[4] - a[4]) > 0.02f || fabsf(last[i].r[5] - a[5]) > 0.02f ||
                                     fabsf(last[i].r[6] - a[6]) > 0.001f || (*(DWORD *)e != 0x70a19c && fabsf(last[i].r[0] - a[0]) > 0.001f))) {
            memcpy(last[i].r, a, sizeof last[i].r); logs++;
            logf_("minimapa: %08lx %p relativo (%.3f, %.3f) tamano (%.3f, %.3f) | +28 (%.3f, %.3f, %.3f, %.3f) +38 (%.3f, %.3f, %.3f, %.3f)",
                  *(DWORD *)e, e, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7],
                  *(float *)(e + 0x38), *(float *)(e + 0x3c), *(float *)(e + 0x40), *(float *)(e + 0x44));
        }
    }
    /* exp138: al abrir el mapa ampliado, foto de sus hijos (vtabla, relativo y absoluto) */
    if (g_log && par && *(DWORD *)par == 0x70a2dc) {
        static BYTE *wasPar; static int big; static DWORD until; static void *seen[64]; static int ns, shots;
        int nowBig = *(float *)(par + 0x30) > 1000.f;
        if (nowBig && (!big || wasPar != par) && shots < 6) { until = GetTickCount() + 400; ns = 0; shots++; logf_("=== mapa ampliado abierto ==="); }
        big = nowBig; wasPar = par;
        if (nowBig && GetTickCount() < until) {
            int q;
            for (q = 0; q < ns && seen[q] != e; q++) ;
            if (q == ns && ns < 64) {
                float *ab = (float *)(e + 0x28);
                seen[ns++] = e;
                logf_("  hijo %08lx %p visible %d relativo (%.3f, %.3f) tamano (%.3f, %.3f) pantalla (%.1f, %.1f) tamano (%.1f, %.1f)",
                      *(DWORD *)e, e, e[0x14], l[0], l[1], l[2], l[3], ab[0], ab[1], ab[2], ab[3]);
            }
        }
    }
    /* exp112: posicion final de los textos 0x709ee0 que no son de la lista de objetos recogidos
     * (buscando el numero de la rueda de objetos) */
    if (g_log && *(DWORD *)e == 0x709ee0 && par && *(DWORD *)par != 0x709a5c) {
        static struct { void *e; float x, y; } last[8];
        static int nl, logs;
        float ax = *(float *)(e + 0x38), ay = *(float *)(e + 0x3c);
        int i;
        for (i = 0; i < nl && last[i].e != e; i++) ;
        if (i == nl && nl < 8) { last[i].e = e; last[i].x = last[i].y = -99.f; nl++; }
        if (i < nl && (last[i].x != ax || last[i].y != ay) && logs < 200) {
            last[i].x = ax; last[i].y = ay; logs++;
            logf_("HUD: texto %p (padre vtabla %08lx, visible %d) en pantalla (%.3f, %.3f), relativo (%.3f, %.3f)",
                  e, *(DWORD *)par, e[0x14], ax, ay, l[0], l[1]);
        }
    }
}

static DWORD WINAPI key_thread(LPVOID p)
{
    int was = 0;
    (void)p;
    for (;;) {
        DWORD pid = 0;
        HWND fg = GetForegroundWindow();
        int down = g_toggleKey && (GetAsyncKeyState(g_toggleKey) & 0x8000);
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (down && !was && pid == GetCurrentProcessId()) {
            g_enabledNow = !g_enabledNow;
            MessageBeep(g_enabledNow ? MB_OK : MB_ICONHAND);   /* sonido distinto para activar / desactivar */
            logf_("coop %s con la tecla (se aplica en la siguiente mision)", g_enabledNow ? "ACTIVADO" : "DESACTIVADO");
        }
        was = down;
        {   /* [HUD] CamuflajeTextoY se puede ajustar con el juego abierto */
            static DWORD lastHud;
            if (GetTickCount() - lastHud > 500) {
                float v;
                {
                    const char *sec = *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET ? "HUDOnline" : "HUD";
                    if (sec != g_hudSec) { g_hudSec = sec; logf_("HUD: ajustes de [%s]", sec); }
                }
                v = ini_float(g_hudSec, "CamuflajeTextoY", 0.67f);
                lastHud = GetTickCount();
                if (g_online) { g_cheatIni = cheats_ini(); g_ffIni = ff_ini(); }   /* exp177, exp178 */
                if (g_online) {   /* exp171: la camara de bala se puede cambiar con el juego abierto */
                    int bc = GetPrivateProfileIntA("Online", "CamaraBala", 1, g_ini) != 0;
                    if (bc != g_bulletCam) { g_bulletCam = bc; logf_("camara de bala: %s (cuenta la del anfitrion)", bc ? "ACTIVADA" : "desactivada"); }
                }
                if (v > -5.f && v < 5.f && v != g_camoTextY) { g_camoTextY = v; logf_("HUD: texto del camuflaje a %.2f", v); }
                v = ini_float(g_hudSec, "CamuflajeTextoX", 1.4f);
                if (v > -5.f && v < 5.f && v != g_camoTextX) { g_camoTextX = v; logf_("HUD: texto del camuflaje X a %.2f", v); }
                {
                    static const char *k[4] = {"BrujulaX", "BrujulaY", "ArmaX", "ArmaY"};
                    int q;
                    for (q = 0; q < 4; q++) {
                        float o = ini_float(g_hudSec, k[q], 0.f);
                        if (o > -1.f && o < 1.f && o != g_hudOff[q]) { g_hudOff[q] = o; logf_("HUD: %s = %.3f", k[q], o); }
                    }
                    {
                        float t = ini_float(g_hudSec, "TextoEscalaX", 1.f);
                        if (t > 0.1f && t < 3.f && t != g_hudTextScale) { g_hudTextScale = t; logf_("HUD: TextoEscalaX = %.3f", t); }
                    }
                    {
                        int on = *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
                        float x = on ? ini_float("HUDOnline", "MapaGrandeX", 1.78f) : 1.f, y = on ? ini_float("HUDOnline", "MapaGrandeY", 1.f) : 1.f;
                        if (x > 0.2f && x < 4.f && y > 0.2f && y < 4.f && (x != g_bigMapSX || y != g_bigMapSY)) {
                            g_bigMapSX = x; g_bigMapSY = y; logf_("HUD: mapa ampliado escala %.3f x %.3f", x, y);
                        }
                        x = on ? ini_float("HUDOnline", "MapaGrandeIconosX", -0.07f) : 0.f; y = on ? ini_float("HUDOnline", "MapaGrandeIconosY", 0.f) : 0.f;
                        if (x > -1.f && x < 1.f && y > -1.f && y < 1.f && (x != g_bigIconDX || y != g_bigIconDY)) {
                            g_bigIconDX = x; g_bigIconDY = y; logf_("HUD: iconos del mapa ampliado desplazados (%.3f, %.3f)", x, y);
                        }
                    }
                    hud_parse_elems();
                }
            }
        }
        /* diagnostico del fin de mision (coop en red): banderas del sistema de mision
         * (0x7ae2e0 fallida, e1 cumplida, e2 fin por red, e3 salir, e4, e5, e6; 0x7ae2e8 espera),
         * fin pedido por el servidor (0x804a20) y estado de ronda del servidor (0x804ac0) */
        if (g_log && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
            static BYTE lastF[7]; static DWORD lastR, lastS; static int init;
            BYTE f[7]; DWORD r = *(BYTE *)0x804a20, st = *(DWORD *)0x804ac0;
            memcpy(f, (void *)0x7ae2e0, 7);
            if (!init || memcmp(f, lastF, 7) || r != lastR || st != lastS) {
                logf_("fin de mision: fallida %d cumplida %d red %d salir %d e4 %d e5 %d e6 %d espera %.1f; servidor: fin pedido %lu, estado ronda %lu",
                      f[0], f[1], f[2], f[3], f[4], f[5], f[6], *(float *)0x7ae2e8, r, st);
                memcpy(lastF, f, 7); lastR = r; lastS = st; init = 1;
            }
        }
        {
            static int was5;
            int d5 = GetAsyncKeyState(VK_F5) & 0x8000;
            if (g_log && d5 && !was5 && pid == GetCurrentProcessId()) {
                MessageBeep(g_netDiag ? MB_ICONHAND : MB_OK);
                if (!g_netDiag) { memset(g_netSite, 0, sizeof g_netSite); g_netOver = 0; memset(g_msgSite, 0, sizeof g_msgSite); g_msgOver = 0; g_netDiag = 1; logf_("=== F5: registro de comprobaciones de red ACTIVADO ==="); }
                else { g_netDiag = 0; logf_("=== F5: registro de comprobaciones de red DESACTIVADO ==="); netdiag_dump(); }
            }
            was5 = d5;
        }
        {
            static int was6;
            int d6 = GetAsyncKeyState(VK_F6) & 0x8000;
            if (g_log && d6 && !was6 && pid == GetCurrentProcessId()) {
                MessageBeep(g_carryDiag ? MB_ICONHAND : MB_OK);
                g_carryDiag = !g_carryDiag; g_carryLogs = 0;
                logf_("=== F6: diagnostico de cargar cuerpo %s ===", g_carryDiag ? "ACTIVADO" : "desactivado");
            }
            was6 = d6;
        }
        {
            static int was7;
            int d7 = GetAsyncKeyState(VK_F7) & 0x8000;
            if (g_log && d7 && !was7 && pid == GetCurrentProcessId()) {
                MessageBeep(g_collOn ? MB_ICONHAND : MB_OK);
                if (!g_collOn) {
                    int k; float z = 0; BYTE *a = (BYTE *)g_lastLocal;
                    (void)a;
                    for (k = 0; k < 8; k++) {   /* Z del jugador mas al norte/sur no importa: el primero valido */
                        BYTE *p = (BYTE *)g_pActors[k], *vb, *node;
                        if (!p || IsBadReadPtr(p, 0x2e4) || *(DWORD *)p != 0x7197f8 || IsBadReadPtr(*(BYTE **)(p + 4), 12)) continue;
                        vb = *(BYTE **)(p + 4);
                        if (IsBadReadPtr(p + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
                        node = *(BYTE **)(p + 4 + *(int *)(vb + 8) + 0xc);
                        if (!node || IsBadReadPtr(node + 8, 12)) continue;
                        logf_("F7: jugador %p en (%.1f, %.1f, %.1f)", p, *(float *)(node + 8), *(float *)(node + 0xc), *(float *)(node + 0x10));
                        if (z == 0 || *(float *)(node + 0x10) > z) z = *(float *)(node + 0x10);
                    }
                    g_collZ = z;
                    memset(g_collSeen, 0, sizeof g_collSeen);
                    g_collOn = 1;
                    logf_("=== F7: anotando colisiones de los jugadores ===");
                } else {
                    g_collOn = 0;
                    logf_("=== F7: fin ===");
                }
            }
            was7 = d7;
        }
        {
            static int was8;
            int d8 = GetAsyncKeyState(VK_F8) & 0x8000;
            if (g_log && d8 && !was8 && pid == GetCurrentProcessId()) {
                MessageBeep(g_wpOn ? MB_ICONHAND : MB_OK);
                if (!g_wpOn) {
                    static int veh;
                    if (!veh) { AddVectoredExceptionHandler(1, wp_handler); veh = 1; }
                    memset(g_wp, 0, sizeof g_wp); g_wpOver = 0;
                    g_wpOn = 1;
                    logf_("=== F8: vigilancia ACTIVADA ===");
                    wp_set(1);
                } else {
                    wp_set(0);
                    g_wpOn = 0;
                    logf_("=== F8: vigilancia DESACTIVADA ===");
                    wp_dump();
                }
            }
            was8 = d8;
        }
        {
            static int was10;
            int d10 = GetAsyncKeyState(VK_F10) & 0x8000;
            if (g_log && d10 && !was10 && pid == GetCurrentProcessId()) {
                MessageBeep(MB_OK);
                logf_("=== F10: volcado (modo %lu) ===", *(DWORD *)ADDR_MODE_CURRENT);
                dump_block("jugador local", g_lastLocal, 0x2c0);
                dump_block("personaje", g_lastActor, 0x340);
                {   /* posicion de cada jugador (en el anfitrion estan todos) */
                    int k;
                    for (k = 0; k < 8; k++) {
                        BYTE *a = (BYTE *)g_pActors[k], *vb, *node;
                        if (!a || IsBadReadPtr(a, 0x2e4) || *(DWORD *)a != 0x7197f8 || IsBadReadPtr(*(BYTE **)(a + 4), 12)) continue;
                        vb = *(BYTE **)(a + 4);
                        if (IsBadReadPtr(a + 4 + *(int *)(vb + 8) + 0xc, 4)) continue;
                        node = *(BYTE **)(a + 4 + *(int *)(vb + 8) + 0xc);
                        if (!node || IsBadReadPtr(node + 8, 12)) continue;
                        logf_("F10: jugador %p (estado %d) en (%.1f, %.1f, %.1f)", a, *(int *)(a + 0x2e0),
                              *(float *)(node + 8), *(float *)(node + 0xc), *(float *)(node + 0x10));
                    }
                }
            }
            was10 = d10;
        }
        {
            static int was11;
            int d11 = GetAsyncKeyState(VK_F11) & 0x8000;
            if (g_online && d11 && !was11 && pid == GetCurrentProcessId() && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET) {
                MessageBeep(MB_ICONHAND);
                InterlockedExchange(&g_suicideReq, 1);
                logf_("=== F11: suicidio (prueba) ===");
            }
            was11 = d11;
        }
        {   /* diagnostico del anunciador de partidas de GameSpy (QR2) */
            static int lastQr = -1;
            int qr = *(BYTE *)0x780de6;
            if (qr != lastQr) { logf_("red: anunciador QR2 %s", qr ? "ACTIVO" : "inactivo"); lastQr = qr; }
        }
        Sleep(30);
    }
    return 0;
}

/* Para otros plugins (XInputPad): 1 si la partida actual es coop */
__declspec(dllexport) int CoopIsActive(void)
{
    return !IsBadReadPtr((void *)ADDR_MODE_CURRENT, 4) && *(DWORD *)ADDR_MODE_CURRENT == 2;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    static const BYTE eLoad[] = {0x8b, 0x15, 0x40, 0x70, 0x75, 0x00};
    static const BYTE eCtrl[] = {0x8a, 0x0d, 0xc8, 0x8c, 0x81, 0x00};
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        char *sl;
        DisableThreadLibraryCalls(h);
        GetModuleFileNameA(h, g_dir, sizeof g_dir);
        if ((sl = strrchr(g_dir, '\\'))) sl[1] = 0;
        load_config();
        CreateMutexA(NULL, FALSE, "SniperElite.Coop.Instancia");
        g_secondInstance = GetLastError() == ERROR_ALREADY_EXISTS;
        g_enabledNow = g_enabled;
        logf_("SniperElite.Coop v" COOP_VERSION " (coop %s)", g_enabled ? "activado" : "desactivado");
        oLoad = (PFN_LOAD)detour(ADDR_FILE_LOADER, hkLoad, 6, eLoad);
        if (!oLoad) return TRUE;   /* exe no reconocido: no hacer nada mas */
        oGetCtrl = (PFN_GETCTRL)detour(ADDR_GET_CONTROLS, hkGetCtrl, 6, eCtrl);
        if (g_online) {
            static const BYTE eType[] = {0x8b, 0x44, 0x24, 0x04, 0xa3, 0xb0, 0x33, 0x7e, 0x00};
            static const BYTE eData[] = {0x8b, 0x44, 0x24, 0x04, 0x56, 0x57};
            oSetType = (PFN_SETTYPE)detour(0x60d340, (void *)hkSetType, 9, eType);
            oCopyAll = (PFN_COPYALL)detour(0x60d360, (void *)hkCopyAll, 6, eData);
            oSetMode = (PFN_SETMODE)detour(0x60d390, (void *)hkSetMode, 6, eData);
            {
                static const BYTE eSb[] = {0xa0, 0x5c, 0x0f, 0x78, 0x00};
                oSbType = (PFN_SBTYPE)detour(0x44afa0, (void *)hkSbType, 5, eSb);
            }
            if (g_onlineRules == MODE_COOP_NET) {
                static const BYTE eSp[] = {0xa0, 0xa4, 0x2e, 0x7e, 0x00};
                patch_mode4_tables();
                patch_call(0x61d57f, (void *)spawn_isnet);
                {
                    static const BYTE eN[] = {0xa0, 0x67, 0x3f, 0x7e, 0x00};
                    oIsNet = (PFN_ISNETG)detour(0x60d650, (void *)hkIsNet, 5, eN);
                    {   /* exp125: tambien con Log=0 (intro del jugador 2) */
                        static const BYTE eM[] = {0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8};
                        static const BYTE eCu[] = {0x51, 0xa0, 0xdf, 0x4b, 0x78, 0x00};
                        oMsgSend = (PFN_MSGSEND)detour(0x453ef0, (void *)hkMsgSend, 6, eM);
                        oCutMsg = (PFN_CUTMSG)detour(0x45a120, (void *)hkCutMsg, 6, eCu);
                    }
                    if (g_log) {
                        {
                            static const BYTE eF[] = {0x8b, 0x4c, 0x24, 0x04, 0x81, 0xf9, 0xff, 0xff, 0x00, 0x00};
                            oFireEv = (PFN_FIREEV)detour(0x459850, (void *)hkFireEv, 10, eF);
                        }
                        {
                            static const BYTE eD[] = {0x56, 0x8b, 0xf1, 0x57, 0x8d, 0x7e, 0xd8};
                            oDeadUpd = (PFN_DEADUPD)detour(0x57bc70, (void *)hkDeadUpd, 7, eD);
                        }
                    }
                }
                {   /* logica de campana en coop en red: estos sitios responden "no es en red" */
                    static const DWORD sites[] = {
                        0x4a6fe8,                       /* reloj de la mision */
                        0x5e4a3d,                       /* gestor de acciones (cargar cuerpos, etc.) */
                        0x5940a3,                       /* disparadores aleatorios de la mision */
                        /* 0x51207a (inventario): exp179, ver inv_cap */
                        0x56d4c8,                       /* equipo inicial: el de campana segun la mision, no el de DM */
                        0x5f8b65,                       /* director de cadaveres: en red ningun cuerpo esta "libre" para cargarlo (jugadores y NPC) */
                        /* TNT (objeto 0xf): en red es una "mina de proximidad" que solo se lanza (F5, exp84) */
                        0x511263,                       /* modo de uso por tipo de objeto: en red lanzar, en campana plantar */
                        0x511bcf, 0x511c4f,             /* nombre y descripcion de la TNT (en red, los de la mina) */
                        /* 0x5175e0 (valor por tipo: 10 en red, 14,14 en campana) se deja como en red: con 14,14
                         * la TNT lanzada sangraba y aguantaba 2 disparos (exp85) */
                        0x503516,                       /* icono de la TNT en el HUD */
                        /* exp165: "puede plantar el objeto que lleva en la mano" (0x562810, desde 0x566bfd,
                         * 0x56a606 y 0x59d909): en red responde "no" de entrada; en campana mira que el objeto
                         * sea de uso "plantar" (0x511240 == 1). TNT, bombas de tiempo y trampas de cable. */
                        0x56281e,
                        /* exp97: brujula del HUD (0x50e1a0): en red apunta como en el multijugador (0x504a40);
                         * en campana, al objetivo activo mas cercano (0x509a90, marcadores de 0x7ae238) */
                        0x50e1a3,
                        /* exp98: Tab (mapa, tecla +0x50 de 0x5646a0): en red abre el menu del multijugador
                         * (0x4a2080) y no la pantalla de Inteligencia de la campana (0x4a1680), que es la
                         * que muestra los objetivos y elige a cual apunta la brujula */
                        0x564714, 0x564787,
                        /* exp99: flechas de los jugadores en el mapa de la Inteligencia (0x4ad4c0 recorre
                         * los jugadores de 0x75a390; en red no dibuja ninguno) */
                        0x4ad4da,
                        /* exp101: indicador de camuflaje junto a la brujula (0x502cc0: nivel +0x1cc del
                         * personaje -> 0/25/50/75 %); en red no se muestra (en su lugar va el icono del bando) */
                        0x502ce6,
                        /* exp151: el nivel de camuflaje (+0x1cc, 0x568980 desde la visibilidad del personaje
                         * +0x3dc) solo se recalcula si no es partida en red (0x56a9c3): el indicador quedaba en 0 % */
                        0x56a9c3,
                        /* exp102: monitor de pulsaciones (0x504890): en red se pone junto a la brujula y queda
                         * siempre visible (tapa el camuflaje); en campana solo sale al usar la mira */
                        0x504894, 0x5048a2,
                        /* exp172: pulso de la mira (0x501750): en red usa siempre x0,75 y no mira las reglas
                         * Pulsaciones y Postura; en campana si */
                        0x501782,
                    };
                    int k;
                    for (k = 0; k < (int)(sizeof sites / sizeof sites[0]); k++) patch_call(sites[k], (void *)spawn_isnet);
                    patch_call(0x51207a, (void *)inv_cap_stub);   /* exp179: inventario sin topes de red, salvo un arma por tipo */
                    /* objetos recogibles: en red, los del nivel no se destruyen al recogerlos sino que
                     * reaparecen al rato (0x57d7d8 al recoger, 0x57d0a3 cuenta atras, 0x57dda2 tiempo al
                     * crearlos). ReaparicionObjetos=0 los deja como en la campana. */
                    if (!g_itemRespawn) {
                        static const DWORD items[] = {0x57d0a3, 0x57d7d8, 0x57dda2};
                        for (k = 0; k < 3; k++) patch_call(items[k], (void *)spawn_isnet);
                    }
                    if (g_itemRespawn) patch_call_to(0x57cf23, 0x512460, (void *)item_resp_time);
                    logf_("online: reaparicion de objetos del mapa %s (%d%% del tiempo)", g_itemRespawn ? "ACTIVADA" : "desactivada", g_itemRespawnPct);
                }
                patch_call_to(0x56f2dd, 0x61d570, (void *)resp_find);
                patch_call_to(0x591787, 0x60d4e0, (void *)spawn_modemask);
                {
                    static const BYTE eV[] = {0x83, 0xec, 0x14, 0x53, 0x55, 0x56};
                    oVTrig = (PFN_VTRIG)detour(0x594c40, (void *)hkVTrig, 6, eV);
                }
                {
                    static const BYTE eX[] = {0x83, 0xec, 0x20, 0x56, 0x8b, 0xf1};
                    oPTrig = (PFN_PTRIG)detour(0x593580, (void *)hkPTrig, 6, eX);
                }
                {
                    static const BYTE eS2[] = {0x83, 0xec, 0x0c, 0x56, 0x57};
                    oPSTrig = (PFN_PSTRIG)detour(0x592f10, (void *)hkPSTrig, 5, eS2);
                }
                {
                    static const BYTE eCo[] = {0x83, 0xec, 0x10, 0x55, 0x56};
                    oColl = (PFN_COLL)detour(0x633c50, (void *)hkColl, 5, eCo);
                }
                {
                    static const DWORD pushes[] = {0x631a60, 0x63269c, 0x632a35, 0x633cff};
                    int k;
                    for (k = 0; k < 4; k++) patch_push(pushes[k], 0x6308c0, (void *)wall_cb);
                    patch_push(0x630ea0, 0x62ef60, (void *)part_cb);
                    patch_push(0x63117b, 0x62ef60, (void *)part_cb);
                    patch_push(0x63134b, 0x62ef60, (void *)part_cb);
                }
                {
                    static const BYTE eCu[] = {0xd9, 0x05, 0x4c, 0x83, 0x76, 0x00};
                    oCorpseUpd = (PFN_DIRUPD)detour(0x5f9b80, (void *)hkCorpseUpd, 6, eCu);
                }
                {
                    static const BYTE eNr[] = {0x83, 0xec, 0x34, 0x56, 0x8b, 0xf1};
                    oNpcRoot = (PFN_NPCROOT)detour(0x552550, (void *)hkNpcRoot, 6, eNr);
                    patch_call_to(0x5525a9, 0x60d650, (void *)npc_isnet);
                }
                {
                    static const BYTE eSt[] = {0xa1, 0x98, 0x94, 0x81, 0x00};
                    static const BYTE eIn[] = {0xa0, 0x3c, 0x95, 0x81, 0x00};
                    oPhStep = (PFN_PHSTEP)detour(0x634af0, (void *)hkPhStep, 5, eSt);
                    {
                        static const BYTE eT[] = {0x0f, 0xb7, 0x44, 0x24, 0x04};
                        oTrkNode1 = (PFN_TRKNODE)detour(0x5f4d00, (void *)hkTrkNode1, 5, eT);
                        oTrkNode2 = (PFN_TRKNODE)detour(0x5f4d50, (void *)hkTrkNode2, 5, eT);
                        logf_("recorridos de vehiculo: %lu nodos al instalar", *(DWORD *)0x7e2590);
                    }
                    if (g_log) oPhInt = (PFN_PHINT)detour(0x634660, (void *)hkPhInt, 5, eIn);
                }
                patch_call_to(0x56f2f0, 0x591860, (void *)resp_spawn);
                patch_call_to(0x5e8972, 0x5e8130, (void *)hkActions); /* exp159 */
                patch_call_to(0x5f9f95, 0x632420, (void *)hkDropSpace1); /* exp162 */
                patch_call_to(0x5556bd, 0x5543a0, (void *)hkMineProx); /* exp168 */
                bala_install(); /* exp171 */
                cheats_install(); /* exp175 */
                patch_call_to(0x61777e, 0x617660, (void *)rules_round); /* exp172 */
                patch_call_to(0x618f94, 0x617660, (void *)rules_round);
                patch_call_to(0x61b57f, 0x617660, (void *)rules_round);
                if (g_log) { patch_call_to(0x526382, 0x523970, (void *)hkExplo1); patch_call_to(0x57b8b1, 0x523970, (void *)hkExplo2); } /* exp166 */
                patch_call_to(0x5f9fef, 0x632420, (void *)hkDropSpace2);
                {   /* exp160: soltar al herido aliado (director de herido del coop) */
                    DWORD *slot = (DWORD *)(0x730520 + 0x48), oldp;
                    if (*slot == 0x5faff0) {
                        VirtualProtect(slot, 4, PAGE_READWRITE, &oldp);
                        *slot = (DWORD)hkCoopCasualty48;
                        VirtualProtect(slot, 4, oldp, &oldp);
                    } else logf_("soltar: vtabla 0x730520+0x48 inesperada (%08lx)", *slot);
                }
                {   /* exp124: antes solo se instalaba con Log=1 */
                    static const BYTE eC[] = {0x64, 0xa1, 0x00, 0x00, 0x00, 0x00};
                    oCanSpawn = (PFN_CANSPAWN)detour(0x591700, (void *)hkCanSpawn, 6, eC);
                }
                {
                    static const BYTE eO[] = {0x51, 0xa0, 0x00, 0x4b, 0x80, 0x00};
                    oOver = (PFN_OVER)detour(0x617ad0, (void *)hkOver, 6, eO);
                }
                oSpec = (PFN_SPEC)detour(0x566a00, (void *)hkSpec, 5, eSp);
                {
                    static const BYTE eCm[] = {0x81, 0xec, 0xd4, 0x01, 0x00, 0x00};
                    oConMsg = (PFN_CONMSG)detour(0x5633c0, (void *)hkConMsg, 6, eCm);
                    logf_("avisos del multijugador: filtro %s", oConMsg ? "OK" : "FALLO");
                    patch_call_to(0x4ff660, 0x60d650, (void *)msgsound_isnet);
                    patch_call_to(0x4a74cb, 0x60d650, (void *)music_isnet);
                    patch_call_to(0x4a72c3, 0x60d650, (void *)music_isnet);
                }
                {
                    static const BYTE eCs[] = {0x83, 0xec, 0x08, 0x56, 0x57};
                    oClSpawn = (PFN_CLSPAWN)detour(0x619720, (void *)hkClSpawn, 5, eCs);
                }
                {
                    static const BYTE eAs[] = {0x56, 0x8b, 0xf1, 0x8b, 0x86, 0xe0, 0x02, 0x00, 0x00};
                    oAState = (PFN_ASTATE)detour(0x56e0b0, (void *)hkAState, 9, eAs);
                }
            }
            logf_("online EXPERIMENTAL activado (mision %s): hooks %s", g_onlineLevel,
                  oSetType && oCopyAll && oSetMode ? "OK" : "FALLARON");
        }
        if (g_autoAim) {
            static const BYTE eEnc[] = {0x56, 0x8b, 0xf1, 0x0f, 0xb7, 0x06};
            void **vt = (void **)ADDR_LOCAL_VTABLE;
            DWORD old;
            if (!IsBadReadPtr(vt, 16) && vt[3] == (void *)0x56b210) {
                oLocalUpd = (PFN_LOCALUPD)vt[3];
                VirtualProtect(&vt[3], 4, PAGE_READWRITE, &old);
                vt[3] = (void *)hkLocalUpd;
                VirtualProtect(&vt[3], 4, old, &old);
                oEncode = (PFN_ENCODE)detour(ADDR_CMD_ENCODE, (void *)hkEncode, 6, eEnc);
                {
                    static const BYTE eCmd[] = {0x83, 0xec, 0x5c, 0x55, 0x8b, 0x6c, 0x24, 0x64};
                    oApplyCmd = (PFN_APPLYCMD)detour(0x570aa0, (void *)hkApplyCmd, 8, eCmd);
                }
                logf_("autoapuntado: hooks de jugador local y codificador %s", oEncode ? "OK" : "FALLARON");
            } else logf_("autoapuntado: vtable del jugador local no reconocida");
        }
        build_scopes();
        hook_iat_createfile();
        hook_iat_wsock();
        if (g_log) {
            static const BYTE eG1[] = {0x8b, 0x4c, 0x24, 0x04, 0x8d, 0x44, 0x24, 0x08};
            static const BYTE eG2[] = {0x81, 0xec, 0x04, 0x04, 0x00, 0x00};
            AddVectoredExceptionHandler(1, crash_handler);
            oGameLog1 = (PFN_GLOG)detour(0x60c760, (void *)hkGameLog1, 8, eG1);
            oGameLog2 = (PFN_GLOG)detour(0x497650, (void *)hkGameLog2, 6, eG2);
            {
                static const BYTE eA[] = {0x81, 0xec, 0xac, 0x08, 0x00, 0x00};
                static const BYTE eS[] = {0x83, 0xec, 0x3c, 0x53, 0x8b, 0x5c, 0x24, 0x44};
                oAssert = (PFN_ASSERT)detour(0x497330, (void *)hkAssert, 6, eA);
                static const BYTE eP[] = {0x56, 0x8b, 0xf1, 0x8b, 0x86, 0x8c, 0x02, 0x00, 0x00};
                oSpawn = (PFN_SPAWN)detour(0x61d7c0, (void *)hkSpawn, 8, eS);
                {
                    static const BYTE eI[] = {0x51, 0xa0, 0x23, 0x13, 0x7d, 0x00};
                    oIAdd = (PFN_IADD)detour(0x512020, (void *)hkIAdd, 6, eI);
                    {
                        static const BYTE eSp[] = {0x83, 0xec, 0x0c, 0x53, 0x55, 0x56};
                        oPSpeech = (PFN_PSPEECH)detour(0x5b7640, (void *)hkPSpeech, 6, eSp);
                    }
                    {
                        static const BYTE eBt[] = {0x8a, 0x41, 0x26, 0x84, 0xc0};
                        static const BYTE eFb[] = {0x83, 0xec, 0x24, 0x57, 0x8b, 0xf9};
                        oBodyType = (PFN_BODYTYPE)detour(0x553570, (void *)hkBodyType, 5, eBt);
                        oFindBody = (PFN_FINDBODY)detour(0x5e69e0, (void *)hkFindBody, 6, eFb);

                    }
                }
                oPState = (PFN_PSTATE)detour(0x56b0a0, (void *)hkPState, 9, eP);
                {
                    static const BYTE eT[] = {0x55, 0x56, 0x57, 0x8b, 0xf1};
                    oTele = (PFN_TELE)detour(0x56df90, (void *)hkTele, 5, eT);
                    {
                        static const BYTE eMs[] = {0x8b,0x44,0x24,0x04,0x83,0xf8,0xff};
                        oMStart = (PFN_MSTART)detour(0x4a5d80, (void *)hkMStart, 7, eMs);
                    }
                    {
                        static const BYTE eMk[] = {0x8b, 0x44, 0x24, 0x04, 0x85, 0xc0};
                        oMarkMsg = (PFN_MARKMSG)detour(0x580ac0, (void *)hkMarkMsg, 6, eMk);
                    }
                }
            }
        }
        {   /* texto del % de camuflaje: la altura sale de g_camoTextY en vez de 0x7096dc */
            BYTE *q = (BYTE *)0x502d7f;
            DWORD old;
            if (!IsBadReadPtr(q, 6) && q[0] == 0xd8 && q[1] == 0x0d && *(DWORD *)(q + 2) == 0x7096dc) {
                VirtualProtect(q, 6, PAGE_EXECUTE_READWRITE, &old);
                *(DWORD *)(q + 2) = (DWORD)&g_camoTextY;
                VirtualProtect(q, 6, old, &old);
                logf_("HUD: texto del camuflaje a %.2f", g_camoTextY);
            }
            q = (BYTE *)0x502d42;
            if (!IsBadReadPtr(q, 6) && q[0] == 0xd8 && q[1] == 0x0d && *(DWORD *)(q + 2) == 0x6fb2e8) {
                VirtualProtect(q, 6, PAGE_EXECUTE_READWRITE, &old);
                *(DWORD *)(q + 2) = (DWORD)&g_camoTextX;
                VirtualProtect(q, 6, old, &old);
            }
        }
        {
            static const BYTE eH[] = {0x83, 0xec, 0x0c, 0x56, 0x8b, 0xf1};
            oHudLay = (PFN_HUDLAY)detour(0x5020c0, (void *)hkHudLay, 6, eH);
            patch_call_to(0x50e02f, 0x60d650, (void *)minimap_isnet);
            patch_call_to(0x505016, 0x607ba0, (void *)hud_clock_time);   /* exp144: reloj de la brujula */
            patch_call_to(0x50504e, 0x60d650, (void *)clock_blink_isnet);   /* exp148: sin parpadeo del reloj */
            patch_call_to(0x56851e, 0x4a2010, (void *)ready_screen);   /* exp149: sin pantalla de Ready */
            patch_call_to(0x6075a3, 0x4a2010, (void *)ready_screen);
            patch_call_to(0x60ae0d, 0x4a2010, (void *)ready_screen);
            {   /* exp150: muerto del servidor (tabla de estados 0x5711d0, estado 4: jmp 0x56f1b0 en 0x5711f6) */
                BYTE *j = (BYTE *)0x5711f6;
                DWORD old;
                if (!IsBadReadPtr(j, 5) && j[0] == 0xE9 && (DWORD)(j + 5) + *(DWORD *)(j + 1) == 0x56f1b0) {
                    VirtualProtect(j, 5, PAGE_EXECUTE_READWRITE, &old);
                    *(DWORD *)(j + 1) = (DWORD)srv_dead_upd - (DWORD)(j + 5);
                    VirtualProtect(j, 5, old, &old);
                } else logf_("ERROR: salto inesperado en 005711f6 (reaparicion automatica)");
                j = (BYTE *)0x5711f1;   /* estado 3: jmp 0x56f050 */
                if (!IsBadReadPtr(j, 5) && j[0] == 0xE9 && (DWORD)(j + 5) + *(DWORD *)(j + 1) == 0x56f050) {
                    VirtualProtect(j, 5, PAGE_EXECUTE_READWRITE, &old);
                    *(DWORD *)(j + 1) = (DWORD)srv_dying_upd - (DWORD)(j + 5);
                    VirtualProtect(j, 5, old, &old);
                } else logf_("ERROR: salto inesperado en 005711f1 (reaparicion automatica)");
                patch_call_to(0x570ae8, 0x56e420, (void *)srv_apply_dead);
                patch_call_to(0x56f6dd, 0x56d4b0, (void *)carry_default_loadout);   /* exp154 */
                {   /* exp156: equipo al reaparecer (vtabla del personaje 0x7197f8 + 0x104) */
                    void **slot = (void **)0x7198fc;
                    if (!IsBadReadPtr(slot, 4) && *slot == (void *)0x56d4b0) {
                        VirtualProtect(slot, 4, PAGE_READWRITE, &old);
                        *slot = (void *)resp_loadout;
                        VirtualProtect(slot, 4, old, &old);
                    } else logf_("ERROR: vtabla inesperada en 007198fc (equipo al reaparecer)");
                }
                patch_call_to(0x571345, 0x56e420, (void *)srv_apply_dead);
            }
            {
                void **vt = (void **)0x709f6c;
                DWORD old;
                if (vt[8] == (void *)0x508080) {
                    oWheelUpd = (PFN_WHEELUPD)vt[8];
                    VirtualProtect(&vt[8], 4, PAGE_READWRITE, &old);
                    vt[8] = (void *)hkWheelUpd;
                    VirtualProtect(&vt[8], 4, old, &old);
                }
            }
            logf_("HUD: desplazamientos brujula (%.3f, %.3f) arma (%.3f, %.3f) %s", g_hudOff[0], g_hudOff[1], g_hudOff[2], g_hudOff[3], oHudLay ? "OK" : "FALLO");
        }
        CreateThread(NULL, 0, key_thread, NULL, 0, NULL);
        logf_("listo");
    }
    return TRUE;
}
