/* ============================================================================
 *  src/icon_bmp.h
 *  ---------------------------------------------------------------------------
 *  Icono pi en formato BMP, 16x16, 1 bit por pixel (blanco sobre negro).
 *
 *  Estructura:
 *    - BMP header       : 14 bytes  (BITMAPFILEHEADER)
 *    - DIB header       : 40 bytes  (BITMAPINFOHEADER)
 *    - Color table      :  8 bytes  (2 entradas * 4 bytes: negro, blanco)
 *    - Pixel data       : 64 bytes  (16 filas * 4 bytes, bottom-up)
 *    Total              : 126 bytes
 *
 *  El patron dibujado es:
 *
 *      .##############.   <- barra superior (filas 2-3 visuales)
 *      .##############.
 *      ...##......##...   <- dos patas (filas 4-12)
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *      ...##......##...
 *
 *  Uso (en app.c):
 *
 *      SDL_RWops *rw = SDL_RWFromConstMem(icon_bmp, (int)sizeof(icon_bmp));
 *      if (rw) {
 *          SDL_Surface *s = SDL_LoadBMP_RW(rw, 1);   // 1 = free rw
 *          if (s) {
 *              SDL_SetWindowIcon(app->window, s);
 *              SDL_FreeSurface(s);
 *          }
 *      }
 * ============================================================================
 */

#ifndef ICON_BMP_H
#define ICON_BMP_H

static const unsigned char icon_bmp[] = {
    /* ---- BMP header (14 bytes) ---- */
    0x42, 0x4D,              /* "BM" firma */
    0x7E, 0x00, 0x00, 0x00,  /* tamano del archivo = 126 (0x7E) */
    0x00, 0x00,              /* reservado 1 */
    0x00, 0x00,              /* reservado 2 */
    0x3E, 0x00, 0x00, 0x00,  /* offset a pixel data = 62 (0x3E) */

    /* ---- DIB header / BITMAPINFOHEADER (40 bytes) ---- */
    0x28, 0x00, 0x00, 0x00,  /* tamano del DIB = 40 */
    0x10, 0x00, 0x00, 0x00,  /* ancho = 16 */
    0x10, 0x00, 0x00, 0x00,  /* alto = 16 (positivo -> bottom-up) */
    0x01, 0x00,              /* planes = 1 */
    0x01, 0x00,              /* bits por pixel = 1 */
    0x00, 0x00, 0x00, 0x00,  /* compresion = 0 (BI_RGB) */
    0x40, 0x00, 0x00, 0x00,  /* tamano de pixel data = 64 (0x40) */
    0x00, 0x00, 0x00, 0x00,  /* x pixeles por metro = 0 */
    0x00, 0x00, 0x00, 0x00,  /* y pixeles por metro = 0 */
    0x02, 0x00, 0x00, 0x00,  /* colores usados = 2 */
    0x02, 0x00, 0x00, 0x00,  /* colores importantes = 2 */

    /* ---- Color table (8 bytes) ---- */
    0x00, 0x00, 0x00, 0x00,  /* color 0: B=0x00 G=0x00 R=0x00 -> negro */
    0xFF, 0xFF, 0xFF, 0x00,  /* color 1: B=0xFF G=0xFF R=0xFF -> blanco */

    /* ---- Pixel data (64 bytes = 16 filas * 4 bytes, bottom-up) ----
     * En BMP 1bpp, cada byte contiene 8 pixeles con el MSB a la
     * izquierda. Las filas se almacenan de abajo hacia arriba, y cada
     * fila se rellena a multiplo de 4 bytes. */
    0x00, 0x00, 0x00, 0x00,  /* fila 15 visual (abajo): vacia */
    0x00, 0x00, 0x00, 0x00,  /* fila 14: vacia */
    0x00, 0x00, 0x00, 0x00,  /* fila 13: vacia */
    0x18, 0x18, 0x00, 0x00,  /* fila 12: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila 11: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila 10: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  9: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  8: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  7: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  6: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  5: dos patas */
    0x18, 0x18, 0x00, 0x00,  /* fila  4: dos patas */
    0x7F, 0xFE, 0x00, 0x00,  /* fila  3 visual: barra superior */
    0x7F, 0xFE, 0x00, 0x00,  /* fila  2 visual: barra superior */
    0x00, 0x00, 0x00, 0x00,  /* fila  1 visual (arriba): vacia */
    0x00, 0x00, 0x00, 0x00,  /* fila  0 visual (arriba): vacia */
};

#endif /* ICON_BMP_H */
