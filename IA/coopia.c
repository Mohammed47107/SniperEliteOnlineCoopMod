/*
 * SniperElite.CoopIA.asi - IA de los NPC en el coop en red de Sniper Elite (2005)
 *
 * Plugin aparte del coop (SniperElite.Coop.asi): todo lo que toca la IA de los NPC va aqui, para poder
 * activarlo o desactivarlo sin tocar el coop. Se configura en scripts\SniperElite.CoopIA.ini:
 *   [IA] Activado=1   ; 0 = el plugin no hace nada
 *        Log=1        ; diagnostico en scripts\SniperElite.CoopIA.log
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

#define IA_VERSION "ia3"
#define ADDR_MODE_CURRENT 0x7e33b0
#define MODE_COOP_NET 4
#define VT_SRV_PLAYER 0x7197f8

static char g_dir[MAX_PATH], g_ini[MAX_PATH], g_logPath[MAX_PATH];
static int g_on = 1, g_log = 1;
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
static volatile LONG g_cRay, g_cRayHit, g_cRayNone;
static volatile LONG g_rayHitIds[6], g_rayHitN[6];
static BYTE *__cdecl hkRay(void *ray, DWORD target, int f)
{
    BYTE *r = ((BYTE *(__cdecl *)(void *, DWORD, int))0x61e3f0)(ray, target, f);
    if (target == 1000 || target == 1001) {
        DWORD hit = (r && !IsBadReadPtr(r + 8, 4)) ? *(DWORD *)(r + 8) : 0xffffffff;
        int i;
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

typedef struct { int cerca, total, alert; } NPCSTAT;
static void npc_cb(BYTE *o, DWORD key, void *ctx)
{
    NPCSTAT *st = (NPCSTAT *)ctx;
    float p[3], best = 1e9f;
    int i, bi = -1;
    (void)key;
    st->total++;
    if (IsBadReadPtr(o, 0x330)) return;
    if (*(long *)(o + 0x2f8) == 2) st->alert++;
    if (!ent_pos(o, p)) return;
    for (i = 0; i < g_npl; i++) {
        float d = dist3(p, g_pl[i].pos);
        if (d < best) { best = d; bi = i; }
    }
    if (bi < 0 || best > 80.f) return;
    st->cerca++;
    if (st->cerca > 12) return;
    logf_("  NPC %p vt %08lx guid %lu a %.0f m de J%d | estado %ld/%ld actitud %ld vista %ld | vision 1000 %.2f 1001 %.2f | visto hace 1000 %.1f s 1001 %.1f s | sigue a %ld",
          o, *(DWORD *)o, ent_guid(o), best, bi, *(long *)(o + 0x2f8), *(long *)(o + 0x2fc), *(long *)(o + 0xec),
          *(long *)(o + 0xdc), *(float *)(o + 0x44), *(float *)(o + 0x48),
          *(float *)0x76833c - *(float *)(o + 0x50), *(float *)0x76833c - *(float *)(o + 0x4c), *(long *)(o + 0x2f0));
}

static int g_dumps;
static void dump(void)
{
    static const DWORD lists[] = {0x75a340, 0x75a378, 0x75a390, 0x75a35c, 0x75a354};
    NPCSTAT st = {0, 0, 0};
    int i, k;
    g_npl = 0;
    for (k = 0; k < 5; k++) list_each(lists[k], find_player_cb, NULL);
    logf_("--- mision %ld, reloj %.1f, %d jugadores", *(long *)0x757530, *(float *)0x76833c, g_npl);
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
    g_cRay = g_cRayHit = g_cRayNone = 0;
    for (i = 0; i < 6; i++) g_rayHitIds[i] = g_rayHitN[i] = 0;
    g_cBrain = g_cBrainNoBody = g_cB24 = g_cB30 = g_cB4c = g_cSenses = g_cSensesNoVis = 0;
    g_cVision = g_cHostile = g_cHostileYes = g_cHostileT1 = g_cHostileT1Yes = g_cFlag = g_cFlagYes = g_cGuid = g_cGuid1000 = 0;
    for (i = 0; i < 8; i++) g_guidSeen[i] = 0;
    if (++g_dumps % 5) return;
    list_each(0x75a35c, npc_cb, &st);
    logf_("NPC con IA: %d (%d en alerta, %d cerca de un jugador)", st.total, st.alert, st.cerca);
}

static DWORD WINAPI worker(LPVOID unused)
{
    int patched = 0;
    (void)unused;
    for (;;) {
        Sleep(2000);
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
            patched = 1;
        }
        if (g_log && is_coop_net()) dump();
    }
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
                  "Log=1        ; 1 = diagnostico en SniperElite.CoopIA.log\n", f);
            fclose(f);
        }
    }
    g_on = GetPrivateProfileIntA("IA", "Activado", 1, g_ini);
    g_log = GetPrivateProfileIntA("IA", "Log", 1, g_ini);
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
        logf_("SniperElite.CoopIA %s: %s, log %s", IA_VERSION, g_on ? "activado" : "DESACTIVADO", g_log ? "si" : "no");
        if (g_on) CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    }
    return TRUE;
}
