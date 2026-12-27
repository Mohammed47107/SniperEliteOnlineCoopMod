/*
 * SniperElite.CoopIA.asi - IA de los NPC en el coop en red de Sniper Elite (2005)
 *
 * Plugin aparte del coop (SniperElite.Coop.asi): todo lo que toca la IA de los NPC va aqui, para poder
 * activarlo o desactivarlo sin tocar el coop. Se configura en scripts\SniperElite.CoopIA.ini:
 *   [IA] Activado=1   ; 0 = el plugin no hace nada
 *        Log=0        ; 1 = diagnostico en scripts\SniperElite.CoopIA.log
 * Solo actua en el coop en red (modo de partida 0x7e33b0 == 4).
 *
 * ia1 (diagnostico): cada 2 s anota los jugadores (personajes del servidor, vtabla 0x7197f8) y los NPC con
 * IA (tabla 0x75a35c) a menos de 80 m de alguno: estado de la IA (+0x2f8: 2 = alerta; +0x2fc subestado),
 * actitud (+0xec), alcance de vista (+0xdc), puntuacion de vision de los jugadores 1000/1001 (+0x44/+0x48)
 * y ultima vez que los vio (+0x50/+0x4c). Ademas, en la vision (0x5b5bd0) se anota el factor de
 * visibilidad de cada jugador (0x56d320, llamada en 0x5b630f).
 *
 * Compilar (desde SniperEliteOnlineCoopMod):
 *   gcc -O2 -Wall -shared -s -o ../scripts/SniperElite.CoopIA.asi IA/coopia.c -static-libgcc
 */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <string.h>

#define IA_VERSION "ia15"
#define ADDR_MODE_CURRENT 0x7e33b0
#define MODE_COOP_NET 4
#define VT_SRV_PLAYER 0x7197f8

static char g_dir[MAX_PATH], g_ini[MAX_PATH], g_logPath[MAX_PATH];
static int g_on = 1, g_log = 1, g_wake = 0, g_wakeDist = 50, g_rayFix = 1, g_think = 1, g_thinkDist = 150;
static CRITICAL_SECTION g_cs;

static void logf_(const char *fmt, ...)
{
    FILE *f;
    va_list ap;
    SYSTEMTIME t;
    if (!g_log) return;
    EnterCriticalSection(&g_cs);
    f = fopen(g_logPath, "a");
    if (f) {
        GetLocalTime(&t);
        fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        fclose(f);
    }
    LeaveCriticalSection(&g_cs);
}

static int is_coop_net(void)
{
    return !IsBadReadPtr((void *)ADDR_MODE_CURRENT, 4) && *(DWORD *)ADDR_MODE_CURRENT == MODE_COOP_NET;
}

/* ---- entidades ---- */
static int ent_pos(BYTE *o, float *p)
{
    BYTE *vb, *nd;
    if (!o || IsBadReadPtr(o, 8)) return 0;
    vb = *(BYTE **)(o + 4);
    if (!vb || IsBadReadPtr(vb, 12) || IsBadReadPtr(o + 4 + *(int *)(vb + 8) + 0xc, 4)) return 0;
    nd = *(BYTE **)(o + 4 + *(int *)(vb + 8) + 0xc);
    if (!nd || IsBadReadPtr(nd + 8, 12)) return 0;
    memcpy(p, nd + 8, 12);
    return 1;
}
/* id (GUID) de la entidad: base virtual +4, entrada +4 = desplazamiento; ahi +8 (como en 0x5b5f53) */
static DWORD ent_guid(BYTE *o)
{
    BYTE *vb;
    if (!o || IsBadReadPtr(o, 8)) return 0;
    vb = *(BYTE **)(o + 4);
    if (!vb || IsBadReadPtr(vb, 8) || IsBadReadPtr(o + *(int *)(vb + 4) + 8, 4)) return 0;
    return *(DWORD *)(o + *(int *)(vb + 4) + 8);
}
static float dist3(const float *a, const float *b)
{
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}

/* tabla hash de entidades: +0 cubetas, +4 cuantas; nodo +0 objeto, +4 clave, +8 siguiente */
typedef void (*ENT_CB)(BYTE *o, DWORD key, void *ctx);
static int list_each(DWORD list, ENT_CB cb, void *ctx)
{
    DWORD *l = (DWORD *)list, **bk;
    int b, n, cnt = 0;
    if (IsBadReadPtr(l, 8)) return 0;
    bk = (DWORD **)l[0]; n = (int)l[1];
    if (!bk || n <= 0 || n > 100000 || IsBadReadPtr(bk, n * 4)) return 0;
    for (b = 0; b < n; b++) {
        DWORD *node;
        int guard = 0;
        for (node = bk[b]; node && !IsBadReadPtr(node, 12) && guard < 4096; node = (DWORD *)node[2], guard++) {
            BYTE *o = (BYTE *)node[0];
            if (!o || IsBadReadPtr(o, 0x400)) continue;
            cnt++;
            if (cb) cb(o, node[1], ctx);
        }
    }
    return cnt;
}

#define MAXP 4
/* posiciones de los jugadores (las deja snap_players en el hilo del plugin) */
static float g_wp[2][3];
static int g_wpOk[2];
static DWORD g_wpGuid[2];
typedef struct { BYTE *o; DWORD guid; float pos[3]; } PLAYER;
static PLAYER g_pl[MAXP];
static int g_npl;
static void find_player_cb(BYTE *o, DWORD key, void *ctx)
{
    int i;
    (void)key; (void)ctx;
    if (*(DWORD *)o != VT_SRV_PLAYER) return;
    for (i = 0; i < g_npl; i++) if (g_pl[i].o == o) return;
    if (g_npl >= MAXP) return;
    g_pl[g_npl].o = o;
    g_pl[g_npl].guid = ent_guid(o);
    if (!ent_pos(o, g_pl[g_npl].pos)) memset(g_pl[g_npl].pos, 0, 12);
    g_npl++;
}

/* factor de visibilidad de cada jugador, visto desde la vision de los NPC */
typedef struct { DWORD guid; float last, minv, maxv; LONG n; } VISREC;
static VISREC g_vis[MAXP];
typedef float (__fastcall *PFN_VISF)(BYTE *, void *, void *);
static float __fastcall hkVisFactor(BYTE *target, void *unused, void *npcPos)
{
    float r = ((PFN_VISF)0x56d320)(target, unused, npcPos);
    if (g_log && is_coop_net()) {
        DWORD g = ent_guid(target);
        int i;
        for (i = 0; i < MAXP; i++) {
            if (g_vis[i].guid == g || !g_vis[i].guid) {
                if (!g_vis[i].guid || !g_vis[i].n) { g_vis[i].guid = g; g_vis[i].minv = g_vis[i].maxv = r; }
                if (r < g_vis[i].minv) g_vis[i].minv = r;
                if (r > g_vis[i].maxv) g_vis[i].maxv = r;
                g_vis[i].last = r;
                InterlockedIncrement(&g_vis[i].n);
                break;
            }
        }
    }
    return r;
}

/* ia2: puntos de control dentro de la vision (0x5b5bd0), para ver en que filtro se descarta al jugador */
static volatile LONG g_cVision, g_cHostile, g_cHostileYes, g_cHostileT1, g_cHostileT1Yes, g_cFlag, g_cFlagYes, g_cGuid, g_cGuid1000;
static volatile LONG g_guidSeen[8];
typedef void (__fastcall *PFN_VISION)(void *, void *, void *, void *, int);
static void __fastcall hkVision(void *vis, void *unused, void *a, void *b, int c)
{
    InterlockedIncrement(&g_cVision);
    ((PFN_VISION)0x5b5bd0)(vis, unused, a, b, c);
}
typedef char (__fastcall *PFN_HOSTILE)(void *, void *, long);
static char __fastcall hkHostile(void *npc, void *unused, long team)
{
    char r = ((PFN_HOSTILE)0x57bad0)(npc, unused, team);
    InterlockedIncrement(&g_cHostile);
    if (r) InterlockedIncrement(&g_cHostileYes);
    if (team == 1) { InterlockedIncrement(&g_cHostileT1); if (r) InterlockedIncrement(&g_cHostileT1Yes); }
    return r;
}
typedef char (__fastcall *PFN_PFLAG)(void *, void *);
static char __fastcall hkPFlag(void *cand, void *unused)
{
    char r = ((PFN_PFLAG)0x56c540)(cand, unused);
    InterlockedIncrement(&g_cFlag);
    if (r) InterlockedIncrement(&g_cFlagYes);
    return r;
}
static void *__cdecl hkGuidLookup(DWORD guid)
{
    int i;
    InterlockedIncrement(&g_cGuid);
    if (guid == 1000 || guid == 1001) InterlockedIncrement(&g_cGuid1000);
    for (i = 0; i < 8; i++) {
        if ((DWORD)g_guidSeen[i] == guid) break;
        if (!g_guidSeen[i]) { g_guidSeen[i] = (LONG)guid; break; }
    }
    return ((void *(__cdecl *)(DWORD))0x50ed50)(guid);
}

/* ia3: un nivel mas arriba. El cerebro de cada NPC (vtabla 0x721048) se actualiza con su metodo +0x14
 * (0x5a8df0): sale enseguida si su cuerpo (+0x3c) no cumple ninguno de sus metodos +0x24/+0x30/+0x4c, y
 * al final llama a los sentidos (0x5b4460, en 0x5a8fd8), que llaman a la vision si existe (+0x468). */
static volatile LONG g_cBrain, g_cBrainNoBody, g_cB24, g_cB30, g_cB4c, g_cSenses, g_cSensesNoVis;
static volatile LONG g_bodyVt[6];
typedef void (__fastcall *PFN_BRAIN)(BYTE *, void *);
static void __fastcall hkBrain(BYTE *br, void *unused)
{
    BYTE *body = br ? *(BYTE **)(br + 0x3c) : NULL;
    InterlockedIncrement(&g_cBrain);
    if (!body || IsBadReadPtr(body, 4) || IsBadReadPtr(*(void **)body, 0x50)) InterlockedIncrement(&g_cBrainNoBody);
    else {
        DWORD *vt = *(DWORD **)body;
        int i;
        if (((char (__fastcall *)(BYTE *, void *))vt[0x24 / 4])(body, 0)) InterlockedIncrement(&g_cB24);
        if (((char (__fastcall *)(BYTE *, void *))vt[0x30 / 4])(body, 0)) InterlockedIncrement(&g_cB30);
        if (((char (__fastcall *)(BYTE *, void *))vt[0x4c / 4])(body, 0)) InterlockedIncrement(&g_cB4c);
        for (i = 0; i < 6; i++) {
            if ((DWORD)g_bodyVt[i] == (DWORD)vt) break;
            if (!g_bodyVt[i]) { g_bodyVt[i] = (LONG)vt; break; }
        }
    }
    ((PFN_BRAIN)0x5a8df0)(br, unused);
}
typedef void (__fastcall *PFN_SENSES)(BYTE *, void *, void *, void *);
static void __fastcall hkSenses(BYTE *se, void *unused, void *a, void *b)
{
    InterlockedIncrement(&g_cSenses);
    if (se && !IsBadReadPtr(se + 0x468, 4) && !*(void **)(se + 0x468)) InterlockedIncrement(&g_cSensesNoVis);
    ((PFN_SENSES)0x5b4460)(se, unused, a, b);
}

/* ia3: rayo de linea de vista de la vision (0x61e3f0(rayo, id del objetivo, 1) en 0x5b664a): el resultado
 * +8 es el id de lo que toco primero; si es el jugador, el NPC lo ve de verdad (0x5b669c). */
static volatile LONG g_cRay, g_cRayHit, g_cRayNone, g_cRayRetry, g_cRayFixed;
static volatile LONG g_rayHitIds[6], g_rayHitN[6];
/* ia4: los ultimos rayos al jugador, con origen (+0), direccion (+0xc) y lo que tocaron, para ver si
 * los que no chocan con nada se quedan cortos o apuntan a otro lado. */
typedef struct { float o[3], d[3], len; DWORD ign, hit; } RAYREC;
static float g_p0[3]; /* posicion del J0 en el ultimo volcado */
static RAYREC g_rayLast[6];
static volatile LONG g_rayLastN;
static BYTE *__cdecl hkRay(void *ray, DWORD target, int f)
{
    BYTE *r = ((BYTE *(__cdecl *)(void *, DWORD, int))0x61e3f0)(ray, target, f);
    if ((target == 1000 || target == 1001) && g_rayFix && r && !IsBadReadPtr(r + 8, 4) && !*(DWORD *)(r + 8)
        && is_coop_net()) {
        /* ia6, ARREGLO B: el rayo apunta a ~1,6 m sobre los pies del jugador y a menudo pasa sin tocar nada
         * (ni pared ni cuerpo). Se repite apuntando al pecho (1 m) y un poco mas largo; si toca al jugador, vale. */
        float pp[3], *ro = (float *)ray;
        int pi = (g_wpOk[0] && g_wpGuid[0] == target) ? 0 : (g_wpOk[1] && g_wpGuid[1] == target) ? 1 : -1;
        if (pi >= 0) {
            memcpy(pp, g_wp[pi], 12);
            BYTE r2[0x24];
            float dx = pp[0] - ro[0], dy = pp[1] + 1.0f - ro[1], dz = pp[2] - ro[2];
            float L = sqrtf(dx * dx + dy * dy + dz * dz);
            if (L > 0.5f) {
                memcpy(r2, ray, sizeof r2);
                ((float *)r2)[3] = dx / L; ((float *)r2)[4] = dy / L; ((float *)r2)[5] = dz / L;
                *(float *)(r2 + 0x1c) = L + 0.5f;
                {
                    BYTE *q = ((BYTE *(__cdecl *)(void *, DWORD, int))0x61e3f0)(r2, target, f);
                    InterlockedIncrement(&g_cRayRetry);
                    if (q && !IsBadReadPtr(q + 8, 4) && *(DWORD *)(q + 8) == target) { InterlockedIncrement(&g_cRayFixed); r = q; }
                    else r = ((BYTE *(__cdecl *)(void *, DWORD, int))0x61e3f0)(ray, target, f); /* deja el resultado original */
                }
            }
        }
    }
    if (target == 1000 || target == 1001) {
        DWORD hit = (r && !IsBadReadPtr(r + 8, 4)) ? *(DWORD *)(r + 8) : 0xffffffff;
        int i;
        float *ro = (float *)ray;
        float dx = ro[0] - g_p0[0], dy = ro[1] - g_p0[1], dz = ro[2] - g_p0[2];
        if (dx * dx + dy * dy + dz * dz < 50.f * 50.f) { /* ia5: solo rayos de NPC a menos de 50 m */
            RAYREC *rr = &g_rayLast[InterlockedIncrement(&g_rayLastN) % 6];
            memcpy(rr->o, ray, 12);
            memcpy(rr->d, (BYTE *)ray + 0xc, 12);
            rr->len = *(float *)((BYTE *)ray + 0x1c);
            rr->ign = *(DWORD *)((BYTE *)ray + 0x18);
            rr->hit = hit;
        }
        InterlockedIncrement(&g_cRay);
        if (hit == target) InterlockedIncrement(&g_cRayHit);
        else if (!hit || hit == 0xffffffff) InterlockedIncrement(&g_cRayNone);
        for (i = 0; i < 6; i++) {
            if ((DWORD)g_rayHitIds[i] == hit) { InterlockedIncrement(&g_rayHitN[i]); break; }
            if (!g_rayHitIds[i]) { g_rayHitIds[i] = (LONG)hit; g_rayHitN[i] = 1; break; }
        }
    }
    return r;
}
static void patch_ptr(DWORD at, DWORD expect, void *fn)
{
    DWORD old;
    if (IsBadReadPtr((void *)at, 4) || *(DWORD *)at != expect) { logf_("ERROR: puntero inesperado en %08lx", at); return; }
    VirtualProtect((void *)at, 4, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)at = (DWORD)fn;
    VirtualProtect((void *)at, 4, old, &old);
}

/* ia4: un nivel mas arriba todavia. Cada NPC (vtabla 0x714b98) se actualiza en 0x552950, llamada desde
 * 0x546b5b solo si 0x57baa0 da si (falla cuando el byte 0x768be4 esta puesto, porque el metodo +0 del NPC
 * siempre da no). Dentro, antes de llegar al cerebro (+0x14 del objeto de 0xd8), hay salidas por los
 * metodos del NPC +0x68, +0x12c (-> +0x170), +0x134 (-> +0x158) y por 0x5519d0 / 0x551710. Se cuentan todas. */
typedef char (__fastcall *PFN_B0)(BYTE *, void *);
/* ia7: ruta de cada NPC dentro de 0x552950 (bits): 1 entra, 2 dormido (+0x68), 4 muerto (+0x16c),
 * 8 vivo (+0x164), 0x10 +0xa4 si (rama sin cerebro), 0x20 +0xa4 no, 0x40 llega a 0x552350, 0x80 y da si,
 * 0x100 llega a 0x5519d0, 0x200 y da si, 0x400 cerebro actualizado */
static BYTE *g_curNpc;
static DWORD g_curBits;
typedef struct { BYTE *o; DWORD bits; } TRK;
static TRK g_trk[512];
static void trk_set(BYTE *o, DWORD bits)
{
    unsigned h = ((DWORD)o >> 4) & 511, k;
    for (k = 0; k < 512; k++, h = (h + 1) & 511)
        if (g_trk[h].o == o || !g_trk[h].o) { g_trk[h].o = o; g_trk[h].bits = bits; return; }
}
static DWORD trk_get(BYTE *o)
{
    unsigned h = ((DWORD)o >> 4) & 511, k;
    for (k = 0; k < 512; k++, h = (h + 1) & 511) {
        if (g_trk[h].o == o) return g_trk[h].bits;
        if (!g_trk[h].o) break;
    }
    return 0;
}
#define TRK(o, b) do { if ((BYTE *)(o) == g_curNpc) g_curBits |= (b); } while (0)
static volatile LONG g_cGate, g_cGateYes, g_cNpcUpd, g_c5519, g_c5519Yes, g_c5517, g_c5517Yes;
static volatile LONG g_cV68, g_cV68Yes, g_cV12c, g_cV12cYes, g_cV134, g_cV134Yes, g_cBrAct, g_cBrActYes;
static PFN_B0 oV68, oV12c, oV134;
/* ia11: otra entrada a la misma actualizacion: el adaptador 0x553240 (ecx -= [ecx-4]; jmp 0x552950), en la
 * vtabla 0x715ea4. Sin esto, los NPC que entran por ahi no tienen g_curNpc y no se les aplican los arreglos. */
static void __fastcall hkNpcUpd(BYTE *o, void *u);
static void __fastcall hkNpcUpdThunk(BYTE *c, void *u)
{
    hkNpcUpd(c - *(int *)(c - 4), u);
}
static char __fastcall hkGate(BYTE *o, void *u)
{
    char r = ((PFN_B0)0x57baa0)(o, u);
    InterlockedIncrement(&g_cGate);
    if (r) InterlockedIncrement(&g_cGateYes);
    return r;
}
/* ia6, ARREGLO A: en el coop en red el nivel carga a la mayoria de los NPC dormidos (0x57b5f0 al leer el
 * nivel) y los disparadores que en la campana los despiertan (mensaje 3 -> 0x57bdb5) casi no llegan. Se
 * despierta a cada NPC dormido cuando un jugador (guid 1000/1001) esta a menos de DistanciaDespertar m. */
static volatile LONG g_cWoken;
/* ia8: la busqueda por id (0x50ed50) no devolvia al jugador; las posiciones las deja el hilo del plugin
 * cada 0,5 s (snap_players), con la misma lectura de listas que el log. */
static void refresh_players(void) { }
static int player_near(const float *p, float dmax, float *dout)
{
    int i, r = 0;
    float best = 1e9f;
    for (i = 0; i < 2; i++)
        if (g_wpOk[i]) {
            float d = dist3(p, g_wp[i]);
            if (d < best) best = d;
            if (d < dmax) r = 1;
        }
    if (dout) *dout = best;
    return r;
}
typedef void (__fastcall *PFN_SLEEP)(BYTE *, void *, int);
static PFN_SLEEP oSleep;
static void __fastcall hkNpcUpd(BYTE *o, void *u)
{
    InterlockedIncrement(&g_cNpcUpd);
    if (g_wake && oSleep && is_coop_net()) {
        BYTE *npc = o - 0x284;
        if (!IsBadReadPtr(npc, 0x330) && *(DWORD *)npc == 0x714b98 && (*(DWORD *)(npc + 0xc) & 1)) {
            float p[3], d;
            refresh_players();
            if (ent_pos(npc, p) && player_near(p, (float)g_wakeDist, &d)) {
                oSleep(npc, 0, 0);
                InterlockedIncrement(&g_cWoken);
                if (g_log) logf_("despierto NPC guid %lu a %.0f m de un jugador", ent_guid(npc), d);
            }
        }
    }
    g_curNpc = o - 0x284; g_curBits = 1;
    ((void (__fastcall *)(BYTE *, void *))0x552950)(o, u);
    trk_set(o - 0x284, g_curBits);
    g_curNpc = NULL;
}
static char __fastcall hk5519(BYTE *o, void *u)
{
    char r = ((PFN_B0)0x5519d0)(o, u);
    TRK(o, r ? 0x300 : 0x100);
    InterlockedIncrement(&g_c5519);
    if (r) InterlockedIncrement(&g_c5519Yes);
    return r;
}
static char __fastcall hk5517(BYTE *o, void *u)
{
    char r = ((PFN_B0)0x551710)(o, u);
    InterlockedIncrement(&g_c5517);
    if (r) InterlockedIncrement(&g_c5517Yes);
    return r;
}
static char __fastcall hkV68(BYTE *o, void *u)
{
    char r = oV68(o, u);
    if (r) TRK(o, 2);
    InterlockedIncrement(&g_cV68);
    if (r) InterlockedIncrement(&g_cV68Yes);
    return r;
}
static char __fastcall hkV12c(BYTE *o, void *u)
{
    char r = oV12c(o, u);
    InterlockedIncrement(&g_cV12c);
    if (r) InterlockedIncrement(&g_cV12cYes);
    return r;
}
static char __fastcall hkV134(BYTE *o, void *u)
{
    char r = oV134(o, u);
    InterlockedIncrement(&g_cV134);
    if (r) InterlockedIncrement(&g_cV134Yes);
    return r;
}
static char __fastcall hkBrAct(BYTE *br, void *u)
{
    char r = br[0x48];
    (void)u;
    InterlockedIncrement(&g_cBrAct);
    if (r) InterlockedIncrement(&g_cBrActYes);
    return r;
}
/* ia5: metodo +0x8c del NPC (0x54eb70 -> 0x57bbc0): con 1 lo "duerme" (bit 0 de +0xc, que hace saltar
 * toda su actualizacion en 0x5529d5), con 0 lo despierta. Se anota quien lo llama. */
static volatile LONG g_sleepLogs;
static void __fastcall hkSleep(BYTE *o, void *u, int on)
{
    DWORD before = (o && !IsBadReadPtr(o + 0xc, 4)) ? *(DWORD *)(o + 0xc) & 1 : 9;
    void *ret = __builtin_return_address(0);
    oSleep(o, u, on);
    if (g_log && InterlockedIncrement(&g_sleepLogs) <= 400)
        logf_("dormir NPC guid %lu: %s (antes %lu, ahora %lu) llamado desde %p | modo %ld",
              ent_guid(o), (on & 0xff) ? "DUERME" : "despierta", before, *(DWORD *)(o + 0xc) & 1, ret, *(long *)0x7e33b0);
}

static PFN_B0 oVa4, oV164, oV16c;
static char __fastcall hkVa4(BYTE *o, void *u) { char r = oVa4(o, u); TRK(o, r ? 0x10 : 0x20); return r; }
static char __fastcall hkV164(BYTE *o, void *u) { TRK(o, 8); return oV164(o, u); }
static char __fastcall hkV16c(BYTE *o, void *u) { TRK(o, 4); return oV16c(o, u); }
/* ia9, ARREGLO A': 0x552350 deja pensar a un NPC tranquilo solo si su zona se ve desde una camara activa
 * (0x412380 -> bits de 0x768ae4). En red eso falla aunque el jugador este al lado. Con PensarSiempre, si
 * hay un jugador a menos de DistanciaPensar m, la respuesta es si. */
static volatile LONG g_cZone, g_cZoneForced;
static BYTE *g_curTank;   /* ia15: tanque que se esta actualizando (los soldados van en g_curNpc) */
static volatile LONG g_cTankSee, g_cTankShell, g_cTankMg;
static char __cdecl hkZoneVis(void *a)
{
    char r = ((char (__cdecl *)(void *))0x412380)(a);
    InterlockedIncrement(&g_cZone);
    if (!r && g_think && (g_curNpc || g_curTank) && is_coop_net()) {
        float p[3];
        if (ent_pos(g_curNpc ? g_curNpc : g_curTank, p) && player_near(p, (float)g_thinkDist, NULL)) {
            InterlockedIncrement(g_curNpc ? &g_cZoneForced : &g_cTankSee);
            r = 1;
        }
    }
    return r;
}
/* ia15, ARREGLO TANQUES: el tanque elige blanco (0x55b020 -> 0x55adf0 -> 0x55a410) con el mismo cerebro y la
 * misma vista que un soldado (0x5a8df0 -> 0x5b4460 -> 0x5b5bd0), y la vista vuelve a preguntar por la zona en
 * 0x5b5c0f. Esa pregunta solo se forzaba para los soldados: el tanque se movia, pero no veia a nadie. */
static int __fastcall hkTankAim(BYTE *t, void *u, int a)
{
    int r;
    g_curTank = t;
    r = ((int (__fastcall *)(BYTE *, void *, int))0x55b020)(t, u, a);
    g_curTank = NULL;
    return r;
}
/* disparos: 0x515470(ranura) sobre el juego de armas del tanque (0 = canon, 1 = ametralladora) */
static void __fastcall hkTankFire(DWORD *arr, void *u, int slot)
{
    static volatile LONG n;
    ((void (__fastcall *)(DWORD *, void *, int))0x515470)(arr, u, slot);
    InterlockedIncrement(slot ? &g_cTankMg : &g_cTankShell);
    if (g_log && !slot && is_coop_net() && InterlockedIncrement(&n) <= 200) {
        BYTE *g = (BYTE *)arr[0];
        logf_("tanque: CANONAZO a %lu", g && !IsBadReadPtr(g, 0xec) ? *(DWORD *)(g + 0xb8) : 0);
    }
}
/* ia11: actualizacion de los TANQUES (Snipe_ServerEntity_Tank, codigo 0x558xxx-0x55bxxx): en 0x55b1b6 solo
 * actuan si 0x558fb0 da si (zona vista desde una camara o +0x189 a 0). Aqui ecx es el tanque. */
static volatile LONG g_cAnimForced;
static char __fastcall hkAnimVis(BYTE *npc, void *u)
{
    char r = ((PFN_B0)0x558fb0)(npc, u);
    if (!r && g_think && is_coop_net()) {
        float p[3];
        if (ent_pos(npc, p) && player_near(p, (float)g_thinkDist, NULL)) { InterlockedIncrement(&g_cAnimForced); r = 1; }
    }
    return r;
}
/* ia11 (diagnostico de muertes): 0x533db0 convierte a un humano del cliente en ragdoll (+0x2fb = 1). Se
 * llama desde la muerte 0x5342ab: rama de red (0x534368/0x5343b7/0x534413, segun las reglas del servidor),
 * rama de campana (0x534539, solo si el golpe tiene la marca 0x4, p. ej. explosion) y 0x535c0c. */
static volatile LONG g_ragLogs;
static int __fastcall hkRagdoll(BYTE *h, void *u, void *a, int b, int c, int d)
{
    DWORD ra = (DWORD)__builtin_return_address(0) - 5;
    int r = ((int (__fastcall *)(BYTE *, void *, void *, int, int, int))0x533db0)(h, u, a, b, c, d);
    if (g_log && InterlockedIncrement(&g_ragLogs) <= 200)
        logf_("ragdoll: humano guid %lu desde %08lx (%s) | ahora ragdoll %d | modo %ld", ent_guid(h), ra,
              ra == 0x534539 ? "rama campana" : ra == 0x535c0c ? "otra" : "rama RED", h && !IsBadReadPtr(h + 0x2fb, 1) ? h[0x2fb] : -1,
              *(long *)0x7e33b0);
    return r;
}
/* ia12 (diagnostico): eleccion de la animacion de muerte del NPC en el servidor: 0x54df13 llama a
 * 0x5e1a50(0xf, a, b, [npc+0x178], banderas de direccion del golpe 0x10/0x20/0x40/0x80 | 0x100000/0x400000)
 * y guarda el resultado en npc+0x64. */
static volatile LONG g_deathLogs;
static int __cdecl hkDeathAnim(int k, int a, int b, int c, DWORD fl)
{
    int r = ((int (__cdecl *)(int, int, int, int, DWORD))0x5e1a50)(k, a, b, c, fl);
    if (g_log && InterlockedIncrement(&g_deathLogs) <= 200)
        logf_("muerte NPC: animacion elegida %d (tipo %d, args %d %d %d, banderas %08lx) | modo %ld", r, k, a, b, c, fl, *(long *)0x7e33b0);
    return r;
}
/* ia12, ARREGLO MUERTES: al morir un humano, 0x5342ab pregunta "es partida en red?" (0x60d650). En red va a
 * la rama de ragdoll del multijugador: el remate de un herido (golpe 0x4000 sin 0x4) acaba en ragdoll en
 * 0x534413. En la campana solo hay ragdoll con explosiones (0x534539). Para los NPC (edi = humano del
 * cliente, guid distinto de 1000/1001) se contesta "no es en red" y van por la rama de campana. */
static int g_deathCamp = 1;
static volatile LONG g_cDeathCamp;
char __cdecl death_isnet(BYTE *hum)
{
    if (g_deathCamp && is_coop_net() && hum && !IsBadReadPtr(hum, 0x300)) {
        DWORD g = ent_guid(hum);
        if (g != 1000 && g != 1001) { InterlockedIncrement(&g_cDeathCamp); return 0; }
    }
    return ((char (__cdecl *)(void))0x60d650)();
}
/* adaptador: pasa edi (el humano) a death_isnet sin tocar otros registros que el llamador use */
__asm__(".globl _hkDeathIsNet\n"
        "_hkDeathIsNet:\n"
        "  push %ecx\n"
        "  push %edx\n"
        "  push %edi\n"
        "  call _death_isnet\n"
        "  add $4, %esp\n"
        "  pop %edx\n"
        "  pop %ecx\n"
        "  ret\n");
void hkDeathIsNet(void);
static char __fastcall hk552350(BYTE *o, void *u) { char r = ((PFN_B0)0x552350)(o, u); TRK(o, r ? 0xc0 : 0x40); return r; }

static void patch_vslot(DWORD at, PFN_B0 *orig, void *fn)
{
    DWORD old;
    if (IsBadReadPtr((void *)at, 4)) { logf_("ERROR: vtabla ilegible en %08lx", at); return; }
    *orig = *(PFN_B0 *)at;
    VirtualProtect((void *)at, 4, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)at = (DWORD)fn;
    VirtualProtect((void *)at, 4, old, &old);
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

typedef struct { int cerca, total, alert, dorm, nc; BYTE *o[12]; float d[12]; int bi[12]; } NPCSTAT;
static void npc_cb(BYTE *o, DWORD key, void *ctx)
{
    NPCSTAT *st = (NPCSTAT *)ctx;
    float p[3], best = 1e9f;
    int i, bi = -1;
    (void)key;
    st->total++;
    if (IsBadReadPtr(o, 0x330)) return;
    if (*(long *)(o + 0x2f8) == 2) st->alert++;
    if (*(DWORD *)(o + 0xc) & 1) st->dorm++;
    if (!ent_pos(o, p)) return;
    for (i = 0; i < g_npl; i++) {
        float d = dist3(p, g_pl[i].pos);
        if (d < best) { best = d; bi = i; }
    }
    if (bi < 0 || best > 80.f) return;
    st->cerca++;
    /* se guardan los 12 mas cercanos y se imprimen ordenados despues */
    {
        int w = -1, k;
        if (st->nc < 12) w = st->nc++;
        else {
            for (k = 0; k < 12; k++) if (w < 0 || st->d[k] > st->d[w]) w = k;
            if (st->d[w] <= best) w = -1;
        }
        if (w >= 0) { st->o[w] = o; st->d[w] = best; st->bi[w] = bi; }
    }
}
static void npc_print(BYTE *o, float best, int bi)
{
    logf_("  NPC %p vt %08lx guid %lu a %.0f m de J%d | dormido %lu ruta %03lx | estado %ld/%ld actitud %ld vista %ld | vision 1000 %.2f 1001 %.2f | visto hace 1000 %.1f s 1001 %.1f s | sigue a %ld",
          o, *(DWORD *)o, ent_guid(o), best, bi, *(DWORD *)(o + 0xc) & 1, trk_get(o), *(long *)(o + 0x2f8), *(long *)(o + 0x2fc), *(long *)(o + 0xec),
          *(long *)(o + 0xdc), *(float *)(o + 0x44), *(float *)(o + 0x48),
          *(float *)0x76833c - *(float *)(o + 0x50), *(float *)0x76833c - *(float *)(o + 0x4c), *(long *)(o + 0x2f0));
}

static void snap_players(void)
{
    static const DWORD pl_lists[] = {0x75a340, 0x75a378, 0x75a390, 0x75a35c, 0x75a354};
    int i, k;
    g_npl = 0;
    for (k = 0; k < 5; k++) list_each(pl_lists[k], find_player_cb, NULL);
    for (i = 0; i < 2; i++) {
        if (i < g_npl) { memcpy(g_wp[i], g_pl[i].pos, 12); g_wpGuid[i] = g_pl[i].guid; }
        g_wpOk[i] = i < g_npl;
    }
}

static int g_dumps;
/* ia15 (diagnostico): estado de cada tanque. +0x1bc asientos (+0x14 ocupantes, +0x34 estado: 3 = sentado; el
 * canon exige uno, 0x558f20), +0x1c4 armas (+0xb8 blanco), +0x178 director -> +0x2ec cerebro (candidatos vistos en
 * +0xfc y recordados en +0x2ac, 6 de 0x24 bytes: +0 id, +0x20 bit 0 valido) */
static void tank_cb(BYTE *o, DWORD key, void *ctx)
{
    char seat[160], gun[160], cand[200];
    float p[3], d = -1.f;
    BYTE *st, *dir, *br;
    DWORD *arr;
    int i, l;
    (void)key; (void)ctx;
    if (*(DWORD *)o != 0x7174b0 || !ent_pos(o, p)) return;
    player_near(p, 1e9f, &d);
    seat[0] = gun[0] = cand[0] = 0;
    st = *(BYTE **)(o + 0x1bc);
    if (st && !IsBadReadPtr(st, 0x74))
        for (i = l = 0; i < 8; i++)
            if (((DWORD *)(st + 0x14))[i] != 999 && l < 130)
                l += snprintf(seat + l, sizeof seat - l, " %lu=%ld", ((DWORD *)(st + 0x14))[i], ((long *)(st + 0x34))[i]);
    arr = *(DWORD **)(o + 0x1c4);
    if (arr && !IsBadReadPtr(arr, 8))
        for (i = l = 0; i < 2; i++) {
            BYTE *g = (BYTE *)arr[i];
            if (g && !IsBadReadPtr(g, 0xec))
                l += snprintf(gun + l, sizeof gun - l, " | %s blanco %lu giro %.2f alto %.2f", i ? "MG" : "canon", *(DWORD *)(g + 0xb8), *(float *)(g + 0xe4), *(float *)(g + 0xe8));
        }
    dir = *(BYTE **)(o + 0x178);
    br = dir && !IsBadReadPtr(dir, 0x32c) ? *(BYTE **)(dir + 0x2ec) : NULL;
    if (br && !IsBadReadPtr(br, 0x470))
        for (i = l = 0; i < 12; i++) {
            BYTE *c = br + (i < 6 ? 0xfc : 0x2ac) + (i % 6) * 0x24;
            if ((c[0x20] & 1) && l < 170) l += snprintf(cand + l, sizeof cand - l, " %s%lu", i < 6 ? "ve:" : "sabe:", *(DWORD *)c);
        }
    logf_("tanque %lu a %.0f m (%.0f, %.0f, %.0f): actua %d, permiso %d/%ld, flags %02x, 1cc %d 1cd %d | asientos%s%s | candidatos%s", ent_guid(o), d, p[0], p[1], p[2],
          o[0x164], o[0x189], *(long *)(o + 0x1e0), o[0x1c1], o[0x1cc], o[0x1cd], seat[0] ? seat : " vacios", gun, cand[0] ? cand : " ninguno");
}
static void dump(void)
{
    static const DWORD lists[] = {0x75a340, 0x75a378, 0x75a390, 0x75a35c, 0x75a354};
    NPCSTAT st;
    int i, k;
    snap_players();
    logf_("--- mision %ld, reloj %.1f, %d jugadores", *(long *)0x757530, *(float *)0x76833c, g_npl);
    if (g_npl) memcpy(g_p0, g_pl[0].pos, 12);
    for (i = 0; i < g_npl; i++) {
        int inl[5];
        for (k = 0; k < 5; k++) {
            DWORD *l = (DWORD *)lists[k], **bk;
            int b, n;
            inl[k] = 0;
            if (IsBadReadPtr(l, 8)) continue;
            bk = (DWORD **)l[0]; n = (int)l[1];
            if (!bk || n <= 0 || n > 100000 || IsBadReadPtr(bk, n * 4)) continue;
            for (b = 0; b < n && !inl[k]; b++) {
                DWORD *node;
                for (node = bk[b]; node && !IsBadReadPtr(node, 12); node = (DWORD *)node[2])
                    if ((BYTE *)node[0] == g_pl[i].o) { inl[k] = 1; break; }
            }
        }
        logf_("J%d %p guid %lu pos (%.1f, %.1f, %.1f) equipo %ld estado %ld bandera238 %08lx | listas 340:%d 378:%d 390:%d 35c:%d 354:%d",
              i, g_pl[i].o, g_pl[i].guid, g_pl[i].pos[0], g_pl[i].pos[1], g_pl[i].pos[2],
              *(long *)(g_pl[i].o + 8), *(long *)(g_pl[i].o + 0x2e0), *(DWORD *)(g_pl[i].o + 0x238),
              inl[0], inl[1], inl[2], inl[3], inl[4]);
    }
    for (i = 0; i < MAXP; i++)
        if (g_vis[i].guid) {
            logf_("visibilidad guid %lu: ultima %.2f min %.2f max %.2f (%ld consultas)", g_vis[i].guid,
                  g_vis[i].last, g_vis[i].minv, g_vis[i].maxv, g_vis[i].n);
            g_vis[i].n = 0;
        }
    logf_("vision: %ld llamadas | bando hostil %ld (si %ld), equipo 1: %ld (si %ld) | bandera jugador %ld (si %ld) | busqueda id %ld (1000/1001: %ld) ids %ld %ld %ld %ld %ld %ld %ld %ld | personajes en 354: %d",
          g_cVision, g_cHostile, g_cHostileYes, g_cHostileT1, g_cHostileT1Yes, g_cFlag, g_cFlagYes, g_cGuid, g_cGuid1000,
          g_guidSeen[0], g_guidSeen[1], g_guidSeen[2], g_guidSeen[3], g_guidSeen[4], g_guidSeen[5], g_guidSeen[6], g_guidSeen[7],
          list_each(0x75a354, NULL, NULL));
    logf_("cerebros: %ld actualizaciones (sin cuerpo %ld) | cuerpo +24 %ld, +30 %ld, +4c %ld | vtablas %08lx %08lx %08lx %08lx | sentidos %ld (sin vision %ld)",
          g_cBrain, g_cBrainNoBody, g_cB24, g_cB30, g_cB4c, g_bodyVt[0], g_bodyVt[1], g_bodyVt[2], g_bodyVt[3], g_cSenses, g_cSensesNoVis);
    logf_("linea de vista al jugador: %ld rayos, %ld lo tocan, %ld sin choque | tocados: %lu x%ld, %lu x%ld, %lu x%ld, %lu x%ld",
          g_cRay, g_cRayHit, g_cRayNone, g_rayHitIds[0], g_rayHitN[0], g_rayHitIds[1], g_rayHitN[1],
          g_rayHitIds[2], g_rayHitN[2], g_rayHitIds[3], g_rayHitN[3]);
    for (i = 0; i < 6 && i < g_rayLastN; i++) {
        RAYREC *rr = &g_rayLast[i];
        float e[3], L = rr->len;
        e[0] = rr->o[0] + rr->d[0] * L; e[1] = rr->o[1] + rr->d[1] * L; e[2] = rr->o[2] + rr->d[2] * L;
        logf_("  rayo de %lu origen (%.1f, %.1f, %.1f) fin (%.1f, %.1f, %.1f) largo %.1f | origen a %.1f m y fin a %.2f m de J0 | toco %lu",
              rr->ign, rr->o[0], rr->o[1], rr->o[2], e[0], e[1], e[2], L,
              g_npl ? dist3(rr->o, g_pl[0].pos) : -1.f, g_npl ? dist3(e, g_pl[0].pos) : -1.f, rr->hit);
    }
    g_rayLastN = 0;
    logf_("actualizacion NPC: puerta %ld (si %ld, byte768be4 %d) | entra %ld | +68 %ld (si %ld) | 5519d0 %ld (si %ld) | 551710 %ld (si %ld) | +12c %ld (si %ld) | +134 %ld (si %ld) | cerebro activo %ld (si %ld)",
          g_cGate, g_cGateYes, *(BYTE *)0x768be4, g_cNpcUpd, g_cV68, g_cV68Yes, g_c5519, g_c5519Yes, g_c5517, g_c5517Yes,
          g_cV12c, g_cV12cYes, g_cV134, g_cV134Yes, g_cBrAct, g_cBrActYes);
    g_cGate = g_cGateYes = g_cNpcUpd = g_cV68 = g_cV68Yes = g_c5519 = g_c5519Yes = g_c5517 = g_c5517Yes = 0;
    g_cV12c = g_cV12cYes = g_cV134 = g_cV134Yes = g_cBrAct = g_cBrActYes = 0;
    logf_("arreglos: muertes por la rama de campana %ld (total) | tanques forzados %ld | zona sin camara %ld (forzadas a pensar %ld) | rayos repetidos al pecho %ld (ahora lo tocan %ld) | NPC despertados %ld (total)",
          g_cDeathCamp, g_cAnimForced, g_cZone, g_cZoneForced, g_cRayRetry, g_cRayFixed, g_cWoken);
    if (g_cAnimForced || g_cTankSee || g_cTankShell || g_cTankMg)
        logf_("tanques: vista forzada %ld | canonazos %ld | rafagas de MG %ld", g_cTankSee, g_cTankShell, g_cTankMg);
    g_cTankSee = g_cTankShell = g_cTankMg = 0;
    g_cZone = g_cZoneForced = g_cAnimForced = 0;
    g_cRayRetry = g_cRayFixed = 0;
    g_cRay = g_cRayHit = g_cRayNone = 0;
    for (i = 0; i < 6; i++) g_rayHitIds[i] = g_rayHitN[i] = 0;
    g_cBrain = g_cBrainNoBody = g_cB24 = g_cB30 = g_cB4c = g_cSenses = g_cSensesNoVis = 0;
    g_cVision = g_cHostile = g_cHostileYes = g_cHostileT1 = g_cHostileT1Yes = g_cFlag = g_cFlagYes = g_cGuid = g_cGuid1000 = 0;
    for (i = 0; i < 8; i++) g_guidSeen[i] = 0;
    if (++g_dumps % 5) return;
    list_each(0x75a388, tank_cb, NULL);
    memset(&st, 0, sizeof st);
    list_each(0x75a35c, npc_cb, &st);
    {
        int a, b;
        for (a = 0; a < st.nc; a++)
            for (b = a + 1; b < st.nc; b++)
                if (st.d[b] < st.d[a]) {
                    BYTE *to = st.o[a]; float td = st.d[a]; int tb = st.bi[a];
                    st.o[a] = st.o[b]; st.d[a] = st.d[b]; st.bi[a] = st.bi[b];
                    st.o[b] = to; st.d[b] = td; st.bi[b] = tb;
                }
        for (a = 0; a < st.nc; a++) npc_print(st.o[a], st.d[a], st.bi[a]);
    }
    logf_("NPC con IA: %d (%d en alerta, %d dormidos, %d cerca de un jugador)", st.total, st.alert, st.dorm, st.cerca);
}

static DWORD WINAPI worker(LPVOID unused)
{
    int patched = 0, tick = 0;
    (void)unused;
    for (;;) {
        Sleep(500);
        if (++tick % 4) {
            if (g_on && patched && is_coop_net()) snap_players();
            continue;
        }
        if (!g_on) continue;
        if (!patched) {
            patch_call_to(0x5b630f, 0x56d320, (void *)hkVisFactor);
            patch_call_to(0x5b4483, 0x5b5bd0, (void *)hkVision);
            patch_call_to(0x5b6020, 0x57bad0, (void *)hkHostile);
            patch_call_to(0x5b6049, 0x56c540, (void *)hkPFlag);
            patch_call_to(0x5b60c9, 0x50ed50, (void *)hkGuidLookup);
            patch_ptr(0x72105c, 0x5a8df0, (void *)hkBrain);
            patch_call_to(0x5a8fd8, 0x5b4460, (void *)hkSenses);
            patch_call_to(0x5b664a, 0x61e3f0, (void *)hkRay);
            patch_call_to(0x546b4c, 0x57baa0, (void *)hkGate);
            patch_call_to(0x546b5b, 0x552950, (void *)hkNpcUpd);
            patch_ptr(0x715ea4, 0x553240, (void *)hkNpcUpdThunk);
            patch_call_to(0x552f25, 0x5519d0, (void *)hk5519);
            patch_call_to(0x552eb9, 0x551710, (void *)hk5517);
            patch_vslot(0x714b98 + 0x68, &oV68, (void *)hkV68);
            patch_vslot(0x714b98 + 0x12c, &oV12c, (void *)hkV12c);
            patch_vslot(0x714b98 + 0x134, &oV134, (void *)hkV134);
            patch_vslot(0x714b98 + 0x8c, (PFN_B0 *)&oSleep, (void *)hkSleep);
            patch_vslot(0x714b98 + 0xa4, &oVa4, (void *)hkVa4);
            patch_vslot(0x714b98 + 0x164, &oV164, (void *)hkV164);
            patch_vslot(0x714b98 + 0x16c, &oV16c, (void *)hkV16c);
            patch_call_to(0x552c69, 0x552350, (void *)hk552350);
            patch_call_to(0x552531, 0x412380, (void *)hkZoneVis);
            /* ia10: la vision (0x5b5bd0) repite la misma comprobacion de zona en 0x5b5c0f; si falla usa un modo
             * reducido que no mira a los personajes. Va dentro de la actualizacion del NPC, asi que g_curNpc vale. */
            patch_call_to(0x5b5c0f, 0x412380, (void *)hkZoneVis);
            patch_call_to(0x55b1b6, 0x558fb0, (void *)hkAnimVis);
            patch_call_to(0x55b1ea, 0x55b020, (void *)hkTankAim);    /* ia15 */
            patch_call_to(0x55ad52, 0x515470, (void *)hkTankFire);
            patch_call_to(0x55a6af, 0x515470, (void *)hkTankFire);
            patch_call_to(0x54df13, 0x5e1a50, (void *)hkDeathAnim);
            patch_call_to(0x5342ab, 0x60d650, (void *)hkDeathIsNet);
            {
                static const DWORD rs[] = {0x534368, 0x5343b7, 0x534413, 0x534539, 0x535c0c};
                int q;
                for (q = 0; q < 5; q++) patch_call_to(rs[q], 0x533db0, (void *)hkRagdoll);
            }
            patch_call_to(0x5d496a, 0x412380, (void *)hkZoneVis); /* cerebro: mirar a los personajes de 354 */
            {
                PFN_B0 dummy;
                if (*(DWORD *)0x72104c == 0x5aa5d0) patch_vslot(0x72104c, &dummy, (void *)hkBrAct);
                else logf_("ERROR: puntero inesperado en 0072104c");
            }
            patched = 1;
        }
        if (g_log && is_coop_net()) dump();
    }
    return 0;
}

/* ia13 (diagnostico de arranque, Log=1 y [IA] MuestrearArranque=1): durante los primeros 120 s se
 * detiene el hilo principal cada 0,5 s y se anota en que direccion esta (EIP) y las primeras direcciones
 * de retorno de su pila, con el modulo al que pertenecen. Sirve para ver en que espera el juego al abrir. */
static DWORD g_mainTid;
static int g_sampleBoot = 1;
static HMODULE mod_base(DWORD a)
{
    MEMORY_BASIC_INFORMATION mi;
    char path[8];
    if (!VirtualQuery((void *)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || mi.Type != MEM_IMAGE) return NULL;
    return GetModuleFileNameA((HMODULE)mi.AllocationBase, path, sizeof path) ? (HMODULE)mi.AllocationBase : NULL;
}
static const char *mod_of(DWORD a, char *buf, int n)
{
    HMODULE m = mod_base(a);
    if (m) {
        char path[MAX_PATH], *q;
        GetModuleFileNameA(m, path, MAX_PATH);
        q = strrchr(path, '\\');
        snprintf(buf, n, "%s+%lx", q ? q + 1 : path, a - (DWORD)m);
    } else snprintf(buf, n, "?%08lx", a);
    return buf;
}
static DWORD WINAPI sampler(LPVOID unused)
{
    HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, g_mainTid);
    DWORD t0 = GetTickCount();
    (void)unused;
    if (!th) { logf_("arranque: no se pudo abrir el hilo principal"); return 0; }
    while (GetTickCount() - t0 < 120000) {
        CONTEXT c;
        DWORD stk[64], ra[4], k = 0, i;
        char b0[96], b1[96], b2[96], b3[96], b4[96];
        Sleep(500);
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (SuspendThread(th) == (DWORD)-1) break;
        if (GetThreadContext(th, &c)) {
            SIZE_T got = 0;
            memset(stk, 0, sizeof stk);
            ReadProcessMemory(GetCurrentProcess(), (void *)c.Esp, stk, sizeof stk, &got);
            ResumeThread(th);
            /* direcciones de retorno plausibles: apuntan a codigo de algun modulo */
            for (i = 0; i < 64 && k < 4; i++) {
                if (stk[i] > 0x10000 && mod_base(stk[i])) ra[k++] = stk[i];
            }
            while (k < 4) ra[k++] = 0;
            logf_("arranque t=%5.1f s | eip %s | pila %s %s %s %s", (GetTickCount() - t0) / 1000.f,
                  mod_of(c.Eip, b0, 96), ra[0] ? mod_of(ra[0], b1, 96) : "-", ra[1] ? mod_of(ra[1], b2, 96) : "-",
                  ra[2] ? mod_of(ra[2], b3, 96) : "-", ra[3] ? mod_of(ra[3], b4, 96) : "-");
        } else ResumeThread(th);
    }
    CloseHandle(th);
    logf_("arranque: fin del muestreo");
    return 0;
}

static void load_ini(void)
{
    if (GetFileAttributesA(g_ini) == INVALID_FILE_ATTRIBUTES) {
        FILE *f = fopen(g_ini, "w");
        if (f) {
            fputs("; Sniper Elite - IA de los NPC en el coop en red (SniperElite.CoopIA.asi)\n"
                  "; Plugin aparte del coop: con Activado=0 no hace nada.\n\n"
                  "[IA]\n"
                  "Activado=1   ; 1 = arreglos de la IA en el coop en red, 0 = IA como sin el plugin\n"
                  "Log=0        ; 1 = diagnostico en SniperElite.CoopIA.log\n"
                  "PensarSiempre=1         ; 1 = los NPC piensan aunque su zona no se vea desde la camara\n"
                  "MuertesCampana=1        ; 1 = los NPC mueren como en la campana (ragdoll solo con explosiones)\n"
                  "DistanciaPensar=150     ; metros a un jugador\n"
                  "DespertarNPC=0          ; 1 = hace aparecer a los NPC aun no aparecidos (NO usar: los saca todos)\n"
                  "DistanciaDespertar=50   ; metros\n"
                  "VistaAlCuerpo=1         ; 1 = si la vista del NPC al jugador no toca nada, se repite al pecho\n", f);
            fclose(f);
        }
    }
    g_on = GetPrivateProfileIntA("IA", "Activado", 1, g_ini);
    g_log = GetPrivateProfileIntA("IA", "Log", 0, g_ini);
    g_wake = GetPrivateProfileIntA("IA", "DespertarNPC", 0, g_ini);
    g_wakeDist = GetPrivateProfileIntA("IA", "DistanciaDespertar", 50, g_ini);
    g_rayFix = GetPrivateProfileIntA("IA", "VistaAlCuerpo", 1, g_ini);
    g_think = GetPrivateProfileIntA("IA", "PensarSiempre", 1, g_ini);
    g_deathCamp = GetPrivateProfileIntA("IA", "MuertesCampana", 1, g_ini);
    g_sampleBoot = GetPrivateProfileIntA("IA", "MuestrearArranque", 1, g_ini);
    g_thinkDist = GetPrivateProfileIntA("IA", "DistanciaPensar", 150, g_ini);
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        char *s;
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_cs);
        GetModuleFileNameA(h, g_dir, MAX_PATH);
        s = strrchr(g_dir, '\\');
        if (s) s[1] = 0;
        snprintf(g_ini, sizeof g_ini, "%sSniperElite.CoopIA.ini", g_dir);
        snprintf(g_logPath, sizeof g_logPath, "%sSniperElite.CoopIA.log", g_dir);
        load_ini();
        DeleteFileA(g_logPath);
        logf_("SniperElite.CoopIA %s: %s, log %s | pensar siempre %d (%d m) | vista al cuerpo %d | despertar %d", IA_VERSION, g_on ? "activado" : "DESACTIVADO", g_log ? "si" : "no", g_think, g_thinkDist, g_rayFix, g_wake);
        if (g_on) CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
        g_mainTid = GetCurrentThreadId();
        if (g_log && g_sampleBoot) CloseHandle(CreateThread(NULL, 0, sampler, NULL, 0, NULL));
    }
    return TRUE;
}
