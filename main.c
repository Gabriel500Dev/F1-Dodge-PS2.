/*
 * F1 DODGE - jogo homebrew para PlayStation 2
 * Usa apenas PS2SDK + gsKit (codigo aberto). Sem assets externos:
 * tudo e desenhado com retangulos.
 *
 * Controles:
 *   Esquerda / Direita : mover o carro
 *   Cima               : acelerar
 *   Baixo              : frear
 *   START              : iniciar / reiniciar
 */

#include <kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tamtypes.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>

#define SCREEN_W     640
#define ROAD_X       160
#define ROAD_W       320
#define LANES        4
#define LANE_W       (ROAD_W / LANES)
#define CAR_W        36
#define CAR_H        64
#define MAX_ENEMIES  8
#define MIN_SPEED    4.0f
#define MAX_SPEED    14.0f

#define RGB(r, g, b) GS_SETREG_RGBAQ((r), (g), (b), 0x80, 0x00)

#define C_GRASS   RGB(30, 130, 45)
#define C_ROAD    RGB(60, 60, 66)
#define C_WHITE   RGB(240, 240, 240)
#define C_RED     RGB(210, 30, 30)
#define C_BLACK   RGB(15, 15, 15)
#define C_DARK    RGB(40, 40, 45)
#define C_YELLOW  RGB(250, 210, 40)
#define C_PANEL   RGB(20, 20, 30)

/* ------------------------------------------------------------------ */
/* Fonte de bitmap 3x5 (so os caracteres necessarios)                  */
/* ------------------------------------------------------------------ */

typedef struct { char c; unsigned char r[5]; } Glyph;

static const Glyph FONT[] = {
    {'0', {7,5,5,5,7}}, {'1', {2,6,2,2,7}}, {'2', {7,1,7,4,7}},
    {'3', {7,1,7,1,7}}, {'4', {5,5,7,1,1}}, {'5', {7,4,7,1,7}},
    {'6', {7,4,7,5,7}}, {'7', {7,1,1,2,2}}, {'8', {7,5,7,5,7}},
    {'9', {7,5,7,1,7}},
    {'A', {2,5,7,5,5}}, {'B', {6,5,6,5,6}}, {'C', {3,4,4,4,3}},
    {'D', {6,5,5,5,6}}, {'E', {7,4,6,4,7}}, {'F', {7,4,6,4,4}},
    {'G', {3,4,5,5,3}}, {'M', {5,7,7,5,5}}, {'O', {2,5,5,5,2}},
    {'P', {6,5,6,4,4}}, {'R', {6,5,6,5,5}}, {'S', {3,4,2,1,6}},
    {'T', {7,2,2,2,2}}, {'V', {5,5,5,5,2}},
};
#define FONT_COUNT ((int)(sizeof(FONT) / sizeof(FONT[0])))

/* ------------------------------------------------------------------ */
/* Estado global                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
    int   active;
    int   lane;
    float x, y;
    float vel;
    u64   body, accent;
} Enemy;

enum { ST_TITLE, ST_PLAY, ST_OVER };

static GSGLOBAL *gs;
static int   screenH;
static float dt = 1.0f;

static char padBuf[256] __attribute__((aligned(64)));

static Enemy enemies[MAX_ENEMIES];
static int   state = ST_TITLE;
static float px, py;
static float scroll = MIN_SPEED;
static float roadOff = 0.0f;
static float distance = 0.0f;
static float spawnDist = 200.0f;
static int   score = 0;
static int   best = 0;
static u32   frame = 0;

/* ------------------------------------------------------------------ */
/* Desenho                                                             */
/* ------------------------------------------------------------------ */

static void rect(float x, float y, float w, float h, u64 color)
{
    gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, color);
}

static void drawText(float x, float y, int scale, u64 color, const char *s)
{
    for (; *s; s++, x += 4 * scale) {
        if (*s == ' ')
            continue;
        for (int i = 0; i < FONT_COUNT; i++) {
            if (FONT[i].c != *s)
                continue;
            for (int row = 0; row < 5; row++)
                for (int col = 0; col < 3; col++)
                    if ((FONT[i].r[row] >> (2 - col)) & 1)
                        rect(x + col * scale, y + row * scale, scale, scale, color);
            break;
        }
    }
}

static int textWidth(const char *s, int scale)
{
    return (int)strlen(s) * 4 * scale - scale;
}

static void drawTextCentered(float y, int scale, u64 color, const char *s)
{
    float x = (SCREEN_W - textWidth(s, scale)) / 2.0f;
    drawText(x + scale, y + scale, scale, C_BLACK, s); /* sombra */
    drawText(x, y, scale, color, s);
}

/* Desenha um carro de F1. up=1: frente para cima (jogador). */
static void drawCar(float cx, float top, int up, u64 body, u64 accent)
{
    /* x, y, w, h (frente no topo, em coordenadas locais) */
    static const int parts[][4] = {
        { 0,  2, 36,  5},  /* 0 asa dianteira   (accent) */
        {14,  7,  8, 14},  /* 1 nariz           (body)   */
        { 0, 10,  8, 14},  /* 2 roda diant. esq (preto)  */
        {28, 10,  8, 14},  /* 3 roda diant. dir (preto)  */
        { 8, 16, 20,  3},  /* 4 eixo            (cinza)  */
        {10, 20, 16, 28},  /* 5 corpo           (body)   */
        {14, 28,  8,  8},  /* 6 cockpit         (escuro) */
        { 0, 42,  9, 16},  /* 7 roda tras. esq  (preto)  */
        {27, 42,  9, 16},  /* 8 roda tras. dir  (preto)  */
        {12, 48, 12,  8},  /* 9 motor           (body)   */
        { 4, 56, 28,  6},  /* 10 asa traseira   (accent) */
    };
    static const int kind[] = {0, 1, 2, 2, 3, 1, 4, 2, 2, 1, 0};

    float left = cx - CAR_W / 2.0f;
    for (int i = 0; i < 11; i++) {
        float ly = up ? parts[i][1] : (CAR_H - parts[i][1] - parts[i][3]);
        u64 col;
        switch (kind[i]) {
            case 0:  col = accent;  break;
            case 1:  col = body;    break;
            case 2:  col = C_BLACK; break;
            case 3:  col = RGB(110, 110, 115); break;
            default: col = C_DARK;  break;
        }
        rect(left + parts[i][0], top + ly, parts[i][2], parts[i][3], col);
    }
}

static void drawRoad(void)
{
    gsKit_clear(gs, C_GRASS);
    rect(ROAD_X, 0, ROAD_W, screenH, C_ROAD);

    /* zebras laterais */
    for (float y = roadOff - 64; y < screenH; y += 64) {
        rect(ROAD_X - 12,    y,      12, 32, C_RED);
        rect(ROAD_X - 12,    y + 32, 12, 32, C_WHITE);
        rect(ROAD_X + ROAD_W, y,      12, 32, C_RED);
        rect(ROAD_X + ROAD_W, y + 32, 12, 32, C_WHITE);
    }
    /* faixas tracejadas */
    for (int i = 1; i < LANES; i++)
        for (float y = roadOff - 64; y < screenH; y += 64)
            rect(ROAD_X + i * LANE_W - 2, y, 4, 32, C_WHITE);
}

static void drawHud(void)
{
    char buf[32];
    rect(8, 8, 190, 40, C_PANEL);
    snprintf(buf, sizeof(buf), "SCORE %d", score);
    drawText(16, 16, 4, C_WHITE, buf);

    /* barra de velocidade */
    float pct = (scroll - MIN_SPEED) / (MAX_SPEED - MIN_SPEED);
    rect(520, 8, 112, 20, C_PANEL);
    rect(524, 12, 104 * pct, 12, pct > 0.8f ? C_RED : C_YELLOW);
}

/* ------------------------------------------------------------------ */
/* Logica                                                              */
/* ------------------------------------------------------------------ */

static u32 readPad(void)
{
    struct padButtonStatus b;
    int st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(0, 0, &b) == 0)
        return 0;
    return 0xffff ^ b.btns;
}

static void resetGame(void)
{
    memset(enemies, 0, sizeof(enemies));
    px = ROAD_X + ROAD_W / 2.0f;
    py = screenH - 110.0f;
    scroll = MIN_SPEED + 2.0f;
    distance = 0;
    spawnDist = 200.0f;
    score = 0;
}

static int level(void)
{
    int l = score / 150;
    return l > 10 ? 10 : l;
}

static void trySpawn(void)
{
    static const u64 bodies[]  = {RGB(40,90,220), RGB(240,160,20), RGB(150,60,200),
                                  RGB(30,170,170), RGB(220,220,220)};
    static const u64 accents[] = {RGB(240,240,240), RGB(30,30,30), RGB(250,210,40),
                                  RGB(210,30,30), RGB(40,90,220)};

    int lane = rand() % LANES;
    int busyOthers = 0;

    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!enemies[i].active)
            continue;
        if (enemies[i].lane == lane && enemies[i].y < 160)
            return;                       /* faixa ocupada no topo */
        if (enemies[i].lane != lane && enemies[i].y < 240)
            busyOthers++;
    }
    if (busyOthers >= LANES - 1)
        return;                           /* sempre deixa uma saida livre */

    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (enemies[i].active)
            continue;
        int c = rand() % 5;
        enemies[i].active = 1;
        enemies[i].lane   = lane;
        enemies[i].x      = ROAD_X + lane * LANE_W + LANE_W / 2.0f;
        enemies[i].y      = -CAR_H - 10;
        enemies[i].vel    = 1.0f + (rand() % 30) / 10.0f + level() * 0.25f;
        enemies[i].body   = bodies[c];
        enemies[i].accent = accents[c];
        return;
    }
}

static int hit(const Enemy *e)
{
    /* caixas um pouco menores que o desenho, para ser justo */
    float ax1 = px - 14,   ax2 = px + 14,   ay1 = py + 4,   ay2 = py + CAR_H - 4;
    float bx1 = e->x - 14, bx2 = e->x + 14, by1 = e->y + 4, by2 = e->y + CAR_H - 4;
    return ax1 < bx2 && ax2 > bx1 && ay1 < by2 && ay2 > by1;
}

static void updatePlay(u32 pad)
{
    if (pad & PAD_LEFT)  px -= 5.0f * dt;
    if (pad & PAD_RIGHT) px += 5.0f * dt;
    if (px < ROAD_X + CAR_W / 2 + 4)            px = ROAD_X + CAR_W / 2 + 4;
    if (px > ROAD_X + ROAD_W - CAR_W / 2 - 4)   px = ROAD_X + ROAD_W - CAR_W / 2 - 4;

    if (pad & PAD_UP)   scroll += 0.15f * dt;
    if (pad & PAD_DOWN) scroll -= 0.25f * dt;
    if (scroll < MIN_SPEED) scroll = MIN_SPEED;
    if (scroll > MAX_SPEED) scroll = MAX_SPEED;

    roadOff += scroll * dt;
    while (roadOff >= 64) roadOff -= 64;

    distance += scroll * dt;
    score = (int)(distance / 20.0f);

    spawnDist -= scroll * dt;
    if (spawnDist <= 0) {
        trySpawn();
        int gap = 190 - level() * 10;
        spawnDist = gap + rand() % 100;
    }

    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!enemies[i].active)
            continue;
        enemies[i].y += (scroll + enemies[i].vel) * dt;
        if (enemies[i].y > screenH + 10) {
            enemies[i].active = 0;
            continue;
        }
        if (hit(&enemies[i])) {
            state = ST_OVER;
            if (score > best) best = score;
        }
    }
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(void)
{
    /* IOP + controle (modulos da propria BIOS do console, nada embutido) */
    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);

    padInit(0);
    padPortOpen(0, 0, padBuf);
    for (int i = 0; i < 100000; i++) {
        int st = padGetState(0, 0);
        if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1)
            break;
    }

    /* video */
    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);

    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    screenH = gs->Height;
    if (gs->Mode == GS_MODE_PAL)
        dt = 1.2f;                     /* PAL roda a 50 Hz: compensa */

    resetGame();
    u32 prevPad = 0;

    for (;;) {
        u32 pad = readPad();
        u32 pressed = pad & ~prevPad;
        prevPad = pad;
        frame++;

        switch (state) {
        case ST_TITLE:
            roadOff += 2.0f * dt;
            while (roadOff >= 64) roadOff -= 64;
            if (pressed & PAD_START) {
                srand(frame);
                resetGame();
                state = ST_PLAY;
            }
            break;
        case ST_PLAY:
            updatePlay(pad);
            break;
        case ST_OVER:
            if (pressed & PAD_START) {
                srand(frame);
                resetGame();
                state = ST_PLAY;
            }
            break;
        }

        /* ---- desenho ---- */
        drawRoad();
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (enemies[i].active)
                drawCar(enemies[i].x, enemies[i].y, 0, enemies[i].body, enemies[i].accent);
        drawCar(px, py, 1, C_RED, C_WHITE);

        if (state == ST_PLAY) {
            drawHud();
        } else if (state == ST_TITLE) {
            rect(ROAD_X + 10, 90, ROAD_W - 20, 110, C_PANEL);
            drawTextCentered(110, 8, C_YELLOW, "F1 DODGE");
            if ((frame / 30) % 2 == 0)
                drawTextCentered(screenH - 60, 4, C_WHITE, "PRESS START");
        } else {
            char buf[32];
            rect(ROAD_X + 10, 90, ROAD_W - 20, 200, C_PANEL);
            drawTextCentered(110, 5, C_RED, "GAME OVER");
            snprintf(buf, sizeof(buf), "SCORE %d", score);
            drawTextCentered(170, 4, C_WHITE, buf);
            snprintf(buf, sizeof(buf), "BEST %d", best);
            drawTextCentered(210, 4, C_YELLOW, buf);
            if ((frame / 30) % 2 == 0)
                drawTextCentered(screenH - 60, 4, C_WHITE, "PRESS START");
        }

        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }

    return 0;
}
