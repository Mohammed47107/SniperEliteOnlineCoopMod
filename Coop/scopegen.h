/*
 * Genera las texturas de mira para pantalla dividida (xxxmp.dds) a partir de las de
 * pantalla completa del propio juego del usuario (xxxpc.dds, DXT5).
 * La imagen se comprime en horizontal para que el visor se vea redondo en media pantalla.
 * Se guardan en una carpeta de cache local; nada de esto se distribuye con el mod.
 */
typedef struct { BYTE r, g, b, a; } RGBA8;

static void dxt_palette(WORD c0, WORD c1, RGBA8 col[4])
{
    col[0].r = (BYTE)(((c0 >> 11) & 31) * 255 / 31); col[0].g = (BYTE)(((c0 >> 5) & 63) * 255 / 63); col[0].b = (BYTE)((c0 & 31) * 255 / 31);
    col[1].r = (BYTE)(((c1 >> 11) & 31) * 255 / 31); col[1].g = (BYTE)(((c1 >> 5) & 63) * 255 / 63); col[1].b = (BYTE)((c1 & 31) * 255 / 31);
    col[2].r = (BYTE)((2 * col[0].r + col[1].r) / 3); col[2].g = (BYTE)((2 * col[0].g + col[1].g) / 3); col[2].b = (BYTE)((2 * col[0].b + col[1].b) / 3);
    col[3].r = (BYTE)((col[0].r + 2 * col[1].r) / 3); col[3].g = (BYTE)((col[0].g + 2 * col[1].g) / 3); col[3].b = (BYTE)((col[0].b + 2 * col[1].b) / 3);
}

static void dxt5_decode_block(const BYTE *blk, RGBA8 out[16])
{
    BYTE a[8]; WORD c0, c1; RGBA8 col[4]; int i;
    unsigned long long abits = 0; DWORD cbits;
    a[0] = blk[0]; a[1] = blk[1];
    if (a[0] > a[1]) { for (i = 1; i < 7; i++) a[i + 1] = (BYTE)(((7 - i) * a[0] + i * a[1]) / 7); }
    else { for (i = 1; i < 5; i++) a[i + 1] = (BYTE)(((5 - i) * a[0] + i * a[1]) / 5); a[6] = 0; a[7] = 255; }
    for (i = 0; i < 6; i++) abits |= (unsigned long long)blk[2 + i] << (8 * i);
    c0 = (WORD)(blk[8] | (blk[9] << 8)); c1 = (WORD)(blk[10] | (blk[11] << 8));
    cbits = blk[12] | (blk[13] << 8) | (blk[14] << 16) | ((DWORD)blk[15] << 24);
    dxt_palette(c0, c1, col);
    for (i = 0; i < 16; i++) {
        out[i] = col[(cbits >> (2 * i)) & 3];
        out[i].a = a[(abits >> (3 * i)) & 7];
    }
}

static WORD to565(int r, int g, int b) { return (WORD)(((r * 31 / 255) << 11) | ((g * 63 / 255) << 5) | (b * 31 / 255)); }

static void dxt5_encode_block(const RGBA8 in[16], BYTE *blk)
{
    int i, amin = 255, amax = 0, rmin = 255, gmin = 255, bmin = 255, rmax = 0, gmax = 0, bmax = 0;
    unsigned long long abits = 0; DWORD cbits = 0; WORD c0, c1; RGBA8 col[4];
    for (i = 0; i < 16; i++) {
        if (in[i].a < amin) amin = in[i].a;
        if (in[i].a > amax) amax = in[i].a;
        if (in[i].r < rmin) rmin = in[i].r;
        if (in[i].r > rmax) rmax = in[i].r;
        if (in[i].g < gmin) gmin = in[i].g;
        if (in[i].g > gmax) gmax = in[i].g;
        if (in[i].b < bmin) bmin = in[i].b;
        if (in[i].b > bmax) bmax = in[i].b;
    }
    /* alfa: modo de 8 valores (a0 > a1); indice 0 = a0 (max), 1 = a1 (min), 2..7 intermedios */
    blk[0] = (BYTE)amax; blk[1] = (BYTE)amin;
    for (i = 0; i < 16; i++) {
        int idx = 0;
        if (amax != amin) {
            int t = ((amax - in[i].a) * 7 + (amax - amin) / 2) / (amax - amin);   /* 0..7 desde amax */
            idx = t == 0 ? 0 : t == 7 ? 1 : t + 1;
        }
        abits |= (unsigned long long)idx << (3 * i);
    }
    for (i = 0; i < 6; i++) blk[2 + i] = (BYTE)(abits >> (8 * i));
    /* color: extremos de la caja de color */
    c0 = to565(rmax, gmax, bmax); c1 = to565(rmin, gmin, bmin);
    if (c0 < c1) { WORD t = c0; c0 = c1; c1 = t; }
    blk[8] = (BYTE)c0; blk[9] = (BYTE)(c0 >> 8); blk[10] = (BYTE)c1; blk[11] = (BYTE)(c1 >> 8);
    if (c0 == c1) { blk[12] = blk[13] = blk[14] = blk[15] = 0; return; }
    dxt_palette(c0, c1, col);
    for (i = 0; i < 16; i++) {
        int k, best = 0, bd = 0x7fffffff;
        for (k = 0; k < 4; k++) {
            int dr = in[i].r - col[k].r, dg = in[i].g - col[k].g, db = in[i].b - col[k].b, d = dr * dr + dg * dg + db * db;
            if (d < bd) { bd = d; best = k; }
        }
        cbits |= (DWORD)best << (2 * i);
    }
    blk[12] = (BYTE)cbits; blk[13] = (BYTE)(cbits >> 8); blk[14] = (BYTE)(cbits >> 16); blk[15] = (BYTE)(cbits >> 24);
}

/* Devuelve 1 si genero (o ya existia) el archivo destino */
static int make_squeezed_scope(const char *src, const char *dst, float squeeze, int atlasRows, float zoom)
{
    FILE *f; long sz; BYTE *buf, *outb; RGBA8 *img, *res; DWORD w, h, x, y, bx, by;
    if (GetFileAttributesA(dst) != INVALID_FILE_ATTRIBUTES) return 1;
    f = fopen(src, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (BYTE *)malloc(sz);
    if (!buf || fread(buf, 1, sz, f) != (size_t)sz) { fclose(f); free(buf); return 0; }
    fclose(f);
    if (sz < 128 || memcmp(buf, "DDS ", 4) || memcmp(buf + 0x54, "DXT5", 4)) { free(buf); return 0; }
    h = *(DWORD *)(buf + 12); w = *(DWORD *)(buf + 16);
    if (w < 8 || h < 8 || w % 4 || h % 4 || 128 + (long)(w * h) > sz) { free(buf); return 0; }
    img = (RGBA8 *)malloc(w * h * sizeof(RGBA8));
    res = (RGBA8 *)malloc(w * h * sizeof(RGBA8));
    outb = (BYTE *)malloc(128 + w * h);
    for (by = 0; by < h / 4; by++) for (bx = 0; bx < w / 4; bx++) {
        RGBA8 px[16]; int i;
        dxt5_decode_block(buf + 128 + (by * (w / 4) + bx) * 16, px);
        for (i = 0; i < 16; i++) img[(by * 4 + i / 4) * w + bx * 4 + i % 4] = px[i];
    }
    /* Como en PS2: ampliar el visor en vertical (zoom) y comprimirlo en horizontal lo justo
     * para que quede redondo. squeeze = proporcion ancho/alto, zoom = ampliacion vertical.
     * Solo se toca la zona del visor (debajo de la franja de atlas); fuera, se repite el borde. */
    {
        int top = atlasRows * (int)h / 1024;
        float cy = (top + (float)h) * 0.5f, cx = w * 0.5f, sx = squeeze * zoom, sy = zoom;
        for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
            float u = ((float)x + 0.5f - cx) / sx + cx - 0.5f;
            float v = ((float)y + 0.5f - cy) / sy + cy - 0.5f, tu, tv;
            int u0, v0, k; RGBA8 p[4], o;
            if ((int)y < top) { res[y * w + x] = img[y * w + x]; continue; }   /* franja de atlas (digitos) intacta */
            if (u < 0) u = 0;
            if (u > (float)(w - 1)) u = (float)(w - 1);
            if (v < (float)top) v = (float)top;
            if (v > (float)(h - 1)) v = (float)(h - 1);
            u0 = (int)u; tu = u - u0; if (u0 >= (int)w - 1) { u0 = (int)w - 2; tu = 1; }
            v0 = (int)v; tv = v - v0; if (v0 >= (int)h - 1) { v0 = (int)h - 2; tv = 1; }
            p[0] = img[v0 * w + u0]; p[1] = img[v0 * w + u0 + 1];
            p[2] = img[(v0 + 1) * w + u0]; p[3] = img[(v0 + 1) * w + u0 + 1];
            for (k = 0; k < 4; k++) {
                float c0 = ((BYTE *)&p[0])[k] + (((BYTE *)&p[1])[k] - ((BYTE *)&p[0])[k]) * tu;
                float c1 = ((BYTE *)&p[2])[k] + (((BYTE *)&p[3])[k] - ((BYTE *)&p[2])[k]) * tu;
                ((BYTE *)&o)[k] = (BYTE)(c0 + (c1 - c0) * tv);
            }
            res[y * w + x] = o;
        }
    }
    memcpy(outb, buf, 128);
    *(DWORD *)(outb + 8) &= ~0x20000u;   /* sin mipmaps */
    *(DWORD *)(outb + 28) = 0;
    for (by = 0; by < h / 4; by++) for (bx = 0; bx < w / 4; bx++) {
        RGBA8 px[16]; int i;
        for (i = 0; i < 16; i++) px[i] = res[(by * 4 + i / 4) * w + bx * 4 + i % 4];
        dxt5_encode_block(px, outb + 128 + (by * (w / 4) + bx) * 16);
    }
    f = fopen(dst, "wb");
    if (f) { fwrite(outb, 1, 128 + w * h, f); fclose(f); }
    free(buf); free(img); free(res); free(outb);
    return f != NULL;
}
