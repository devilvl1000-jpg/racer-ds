// RACER DS 3D — 3D-гонка для Nintendo DS (libnds / devkitARM)
//
// Верх: аппаратный 3D (трасса с ограждением, небо, горы, дома, фонари, машины, камера сзади, HUD).
// Низ: кабина — приборы, миникарта (соперники кружками), руль (крутится стилусом),
//      рычаг КПП (H-схема + задний ход R).
//
// Меню: START / ТРАССА (день, закат, ночь). Тап по кнопкам или D-pad + A.
// Кнопки: A газ, B тормоз, D-pad влево/вправо руль (вместе со стилусом), L/R передачи, START — меню.
// Стилус: крутит руль и двигает рычаг КПП (пока он на рычаге, руль не держится).

#include <nds.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cockpit_data.h"
#include "models_data.h"

#define W 256
#define H 192
#define TOTAL 1200.0f
#define STEP 4.0f
#define MN 300
#define WS 3.0f
#define HWD 9.0f
#define WALL (HWD + 6.2f)
#define VS (1.0f / 40.0f)
#define PI_F 3.14159265f
#define RGB(r, g, b) (RGB15(r, g, b) | BIT(15))
#define R5(c) ((c) & 31)
#define G5(c) (((c) >> 5) & 31)
#define B5(c) (((c) >> 10) & 31)

static u16 botBuf[W * H];
static u16 *botVram;

// ================= 2D-примитивы =================
static inline void put(u16 *b, int x, int y, u16 c) {
    if ((unsigned)x < W && (unsigned)y < H) b[y * W + x] = c;
}
static void hline(u16 *b, int y, int x0, int x1, u16 c) {
    if ((unsigned)y >= H) return;
    if (x0 < 0) x0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    for (int x = x0; x <= x1; x++) b[y * W + x] = c;
}
static void rect(u16 *b, int x, int y, int w, int h, u16 c) {
    for (int j = 0; j < h; j++) hline(b, y + j, x, x + w - 1, c);
}
static void line(u16 *b, int x0, int y0, int x1, int y1, u16 c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        put(b, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void disc(u16 *b, int cx, int cy, int r, u16 c) {
    for (int y = -r; y <= r; y++) {
        int w = (int)sqrtf((float)(r * r - y * y) + 0.5f);
        hline(b, cy + y, cx - w, cx + w, c);
    }
}
static void thick(u16 *b, int x0, int y0, int x1, int y1, int r, u16 c) {
    for (int i = 0; i <= 24; i++) disc(b, x0 + (x1 - x0) * i / 24, y0 + (y1 - y0) * i / 24, r, c);
}
// шрифт 3x5
static const struct { char c; u8 r[5]; } FT[] = {
    {'0',{7,5,5,5,7}},{'1',{2,6,2,2,7}},{'2',{7,1,7,4,7}},{'3',{7,1,7,1,7}},{'4',{5,5,7,1,1}},
    {'5',{7,4,7,1,7}},{'6',{7,4,7,5,7}},{'7',{7,1,1,1,1}},{'8',{7,5,7,5,7}},{'9',{7,5,7,1,7}},
    {'A',{2,5,7,5,5}},{'B',{6,5,6,5,6}},{'J',{1,1,1,5,7}},{'Q',{7,5,5,7,1}},{'V',{5,5,5,5,2}},{'X',{5,5,2,5,5}},{'Z',{7,1,2,4,7}},{'=',{0,7,0,7,0}},{'?',{7,1,2,0,2}},{'C',{7,4,4,4,7}},{'D',{6,5,5,5,6}},{'E',{7,4,6,4,7}},{'F',{7,4,6,4,4}},
    {'G',{7,4,5,5,7}},{'H',{5,5,7,5,5}},{'I',{7,2,2,2,7}},{'K',{5,5,6,5,5}},{'L',{4,4,4,4,7}},
    {'M',{7,7,5,5,5}},{'N',{5,7,7,5,5}},{'O',{7,5,5,5,7}},{'P',{7,5,7,4,4}},{'R',{6,5,6,5,5}},
    {'S',{7,4,7,1,7}},{'T',{7,2,2,2,2}},{'U',{5,5,5,5,7}},{'W',{5,5,7,7,5}},{'Y',{5,5,2,2,2}},
    {':',{0,2,0,2,0}},{'!',{2,2,2,0,2}},{'.',{0,0,0,0,2}},{'/',{1,1,2,4,4}},{'-',{0,0,7,0,0}}
};
#define NFT ((int)(sizeof(FT) / sizeof(FT[0])))
static const u8 *glyphRows(char c) {
    for (int i = 0; i < NFT; i++) if (FT[i].c == c) return FT[i].r;
    return 0;
}
static void chr(u16 *b, char c, int x, int y, int s, u16 col) {
    const u8 *r = glyphRows(c);
    if (!r) return;
    for (int j = 0; j < 5; j++)
        for (int k = 0; k < 3; k++)
            if (r[j] & (4 >> k)) rect(b, x + k * s, y + j * s, s, s, col);
}
static int tlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void text(u16 *b, const char *s, int x, int y, int sc, u16 col) {
    for (int i = 0; s[i]; i++) chr(b, s[i], x + i * 4 * sc, y, sc, col);
}
static void textc(u16 *b, const char *s, int cx, int y, int sc, u16 col) {
    text(b, s, cx - (tlen(s) * 4 * sc - sc) / 2, y, sc, col);
}
static void textOut(u16 *b, const char *s, int cx, int y, int sc, u16 col) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) textc(b, s, cx + dx, y + dy, sc, RGB(1, 1, 2));
    textc(b, s, cx, y, sc, col);
}

// ================= трасса =================
typedef struct { float len, curve; } Seg;
static const Seg S0[] = {{150, 0.0f}, {100, 0.8f}, {80, 0.0f}, {120, -0.6f}, {100, 1.0f}, {60, 0.0f},
    {140, 1.2f}, {80, -0.8f}, {120, 0.9f}, {100, 0.0f}, {150, 1.1f}};
static const Seg S1[] = {{300, 0}, {300, 1}, {300, 0}, {300, 1}};
static const Seg S2[] = {{100, 0}, {100, 1}, {100, -1}, {100, 1}, {100, -1}, {100, 0}, {100, 1.5f}, {100, 0}, {100, 1.5f}, {100, 0}, {100, 1}, {100, 0}};
static const Seg S3[] = {{120, 0}, {70, 1.8f}, {100, 0}, {70, -1.8f}, {100, 0}, {90, 1.6f}, {120, 0}, {70, 1.8f}, {110, 0}, {90, 1}, {150, 0}, {110, 1}};
typedef struct { const char *name; int n; const Seg *s; } Trk;
static const Trk TRK[4] = {{"CLASSIC", 11, S0}, {"OVAL", 4, S1}, {"SNAKE", 12, S2}, {"HAIRPIN", 12, S3}};
static const Seg *segs = S0;
static int nseg = 11;
#define NSEG nseg
static float curveAt(float z) {
    while (z >= TOTAL) z -= TOTAL;
    while (z < 0) z += TOTAL;
    for (int i = 0; i < NSEG; i++) {
        if (z < segs[i].len) return segs[i].curve;
        z -= segs[i].len;
    }
    return 0;
}
static float PX[MN], PZ[MN], NX[MN], NZ[MN], TX[MN], TZ[MN];
static float obX[10], obZ[10]; static int obI[10];
static float rcX[7], rcZ[7]; static int rcI[7], rcT[7], rcK[7];   // ремонтные ящики
static int mapX[MN], mapY[MN];
#define MAP_X 202
#define MAP_Y 6
#define MAP_W 46
#define MAP_H 46

static void buildTrack(void) {
    static float fx[MN], fy[MN];
    float sum = 0;
    for (int i = 0; i < NSEG; i++) sum += segs[i].len * segs[i].curve;
    float k = 2.0f * PI_F / sum, h = 0, x = 0, y = 0;
    for (int i = 0; i < MN; i++) {
        fx[i] = x; fy[i] = y;
        h += curveAt(i * STEP) * k * STEP;
        x += cosf(h) * STEP;
        y += sinf(h) * STEP;
    }
    for (int i = 0; i < MN; i++) { fx[i] -= x * i / MN; fy[i] -= y * i / MN; }
    float minx = fx[0], maxx = fx[0], miny = fy[0], maxy = fy[0];
    for (int i = 1; i < MN; i++) {
        if (fx[i] < minx) minx = fx[i];
        if (fx[i] > maxx) maxx = fx[i];
        if (fy[i] < miny) miny = fy[i];
        if (fy[i] > maxy) maxy = fy[i];
    }
    float sx = (MAP_W - 6) / (maxx - minx + 0.001f), sy = (MAP_H - 6) / (maxy - miny + 0.001f);
    float s = sx < sy ? sx : sy;
    float ox = MAP_X + MAP_W / 2 - (minx + maxx) * 0.5f * s;
    float oy = MAP_Y + MAP_H / 2 - (miny + maxy) * 0.5f * s;
    for (int i = 0; i < MN; i++) {
        mapX[i] = (int)(fx[i] * s + ox);
        mapY[i] = (int)(fy[i] * s + oy);
        PX[i] = fx[i] * WS;
        PZ[i] = fy[i] * WS;
    }
    for (int i = 0; i < MN; i++) {
        int a = (i + MN - 1) % MN, b = (i + 1) % MN;
        float tx = PX[b] - PX[a], tz = PZ[b] - PZ[a];
        float l = sqrtf(tx * tx + tz * tz);
        TX[i] = tx / l; TZ[i] = tz / l;
        NX[i] = -TZ[i]; NZ[i] = TX[i];
    }
    static const float LS[10] = {-7, 6.5f, 1.5f, -7.5f, 7.5f, -6.5f, 2.8f, 0.3f, 7, -6};
    for (int n = 0; n < 10; n++) {   // препятствия на дороге: конусы и бочки
        int i = 24 + n * 27;
        obI[n] = i; obX[n] = PX[i] + NX[i] * LS[n]; obZ[n] = PZ[i] + NZ[i] * LS[n];
    }
    static const int RI[7] = {50, 140, 230, 38, 118, 196, 274}, RK[7] = {0, 0, 0, 1, 1, 1, 1};
    static const float RL[7] = {-3, 3, 0, 3, -3, 3, -3};
    for (int n = 0; n < 7; n++) { rcK[n] = RK[n]; rcI[n] = RI[n]; rcX[n] = PX[RI[n]] + NX[RI[n]] * RL[n]; rcZ[n] = PZ[RI[n]] + NZ[RI[n]] * RL[n]; }
}
static void at(float s, float *x, float *z, float *tx, float *tz) {
    while (s >= TOTAL) s -= TOTAL;
    while (s < 0) s += TOTAL;
    float f = s / STEP;
    int i = (int)f, j = (i + 1) % MN;
    float u = f - i, dx = PX[j] - PX[i], dz = PZ[j] - PZ[i];
    float l = sqrtf(dx * dx + dz * dz);
    *x = PX[i] + dx * u; *z = PZ[i] + dz * u;
    *tx = dx / l; *tz = dz / l;
}

// ================= темы трасс =================
typedef struct {
    const char *name;
    u16 skyTop, skyHor, clear, mount, lamp;
    u16 grass[2], road[2], bld[4], tree[2];
} Theme;
static const Theme TH[3] = {
    {"DAY",   RGB(7,15,26), RGB(24,28,31), RGB(7,17,8), RGB(13,17,20), RGB(18,18,19),
     {RGB(5,18,7), RGB(7,21,9)}, {RGB(13,13,14), RGB(14,14,15)},
     {RGB(21,22,24), RGB(19,18,17), RGB(25,20,15), RGB(15,18,21)}, {RGB(3,13,5), RGB(5,17,7)}},
    {"DUSK",  RGB(11,7,17), RGB(31,21,13), RGB(17,15,7), RGB(13,9,13), RGB(31,26,12),
     {RGB(17,15,7), RGB(19,17,8)}, {RGB(11,10,11), RGB(12,11,12)},
     {RGB(21,15,13), RGB(17,13,15), RGB(24,17,13), RGB(15,13,17)}, {RGB(11,13,5), RGB(13,15,6)}},
    {"NIGHT", RGB(1,1,4), RGB(3,4,10), RGB(2,6,3), RGB(1,2,6), RGB(31,29,20),
     {RGB(2,6,3), RGB(3,7,4)}, {RGB(5,5,7), RGB(6,6,8)},
     {RGB(5,6,10), RGB(7,7,11), RGB(5,5,9), RGB(7,6,9)}, {RGB(1,5,2), RGB(2,6,3)}}
};

// ================= машины и состояние =================
typedef struct { float p, z, x, speed; int r, g, b; int stun; int hpc, out, dy; float bx, mult; } Car;
static Car cars[3] = {
    {0, 0, -0.5f, 70, 28, 4, 4, 0},
    {0, 0,  0.5f, 82, 4, 10, 28, 0},
    {0, 0, -0.2f, 64, 4, 24, 8, 0}
};
enum { ST_MENU, ST_COUNT, ST_RACE, ST_DONE };
static int state = ST_MENU, thIdx = 0, sel = 0, countT = 0, raceT = 0, finT = 0, finPlace = 1;

static float pos = 0, speed = 0, rpm = 0;
static float carX, carZ, hd, vx, vz, steerS, camH, dlat, menuAng = 0;
static int ci = 0;
static int gear = 0, clutch = 0, laps = 0, hit = 0, steerIn = 0, braking = 0;

static int nitSw = 0, nitLock = 0;   // тумблер нитро и блокировка (кадры)
static int carIdx = 0, trkIdx = 0, nit = 0, nitBtn = 0, gb = 0, gbT = 0, hasGun = 0, ammo = 6, tgt = 0;
static int cd = 0, flash = 0, msgT = 0, newRec = 0, prevBest = 0, muted = 0, recT[12];   // рекорды: трасса*3 + сложность
typedef struct { float x, y, z, vx, vy, vz, s, gr; int l, L; u8 r, g, b; float gv; } Fx;
static Fx fxs[64];   // частицы: дым и огонь
static Fx *fxSpawn(float x, float y, float z, int r, int g, int b, float s, int life, float vx, float vy, float vz, float gr) {
    static Fx dummy;
    for (int i = 0; i < 64; i++) if (fxs[i].l <= 0) {
        fxs[i] = (Fx){x, y, z, vx, vy, vz, s, gr, life, life, (u8)r, (u8)g, (u8)b, 0};
        return &fxs[i];
    }
    return &dummy;
}
static void fxStep(void) {
    for (int i = 0; i < 64; i++) if (fxs[i].l > 0) { fxs[i].l--; fxs[i].vy -= fxs[i].gv; fxs[i].x += fxs[i].vx; fxs[i].y += fxs[i].vy; fxs[i].z += fxs[i].vz; }
}
static int fwN = 0;   // счётчик салюта
static int inCar = 0;   // вид из салона (кнопка A)
static int diff = 1, wrecked = 0, dmgF = 0, shield = 0;
static float hp = 100;
static const float DIFV[3] = {0.85f, 1.0f, 1.18f}, DIFD[3] = {0.6f, 1.0f, 1.5f};
static const char *DIFN[3] = {"EASY", "NORMAL", "HARD"};
static float nitro = 100, gunK = 0;
static const char *msg = "";
static const int PAINT[3][3] = {{31, 24, 0}, {31, 15, 0}, {30, 30, 30}};
static const char *CN[3] = {"CAMARO", "CHARGER", "TESTAROSSA"};
static const float gearTop[7] = {0, 45, 80, 120, 160, 200, 25};
static const float gearAcc[6] = {0, 1.05f, 0.70f, 0.50f, 0.36f, 0.27f};

// рычаг КПП (H-схема) и руль
static const int SX[3] = {184, 211, 238};
#define G_TOP 94
#define D_TOP 69   // цифры передач над рычагом (в картинке кабины)
#define D_BOT 162  // цифры под рычагом
#define G_CY 110
#define G_BOT 154
#define WCX 89
#define WCY 123
#define WR 65
static int kx = 211, ky = 110, grabbed = 0;
static float wA = 0, wPhi = 0, wheelV = 0;

static int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
static float wrapA(float a) { return atan2f(sinf(a), cosf(a)); }
static int nearSlot(int x) {
    int b = 0;
    for (int i = 1; i < 3; i++) if (abs(x - SX[i]) < abs(x - SX[b])) b = i;
    return b;
}
static void moveKnob(int tx, int ty) {
    if (abs(ky - G_CY) < 6) {
        kx = clampi(tx, SX[0], SX[2]);
        int s = nearSlot(kx);
        if (abs(kx - SX[s]) < 8) { kx = SX[s]; ky += clampi(clampi(ty, G_TOP, G_BOT) - ky, -8, 8); }
        else ky = G_CY;
    } else {
        int s = nearSlot(kx);
        kx = SX[s];
        ky += clampi(clampi(ty, G_TOP, G_BOT) - ky, -8, 8);  // не перепрыгивает нейтраль
    }
}
static int gearFromKnob(void) {
    int s = nearSlot(kx);
    if (abs(kx - SX[s]) > 3) return 0;
    if (ky <= G_TOP + 5) return 1 + s * 2;
    if (ky >= G_BOT - 5) return s < 2 ? 2 + s * 2 : 6;
    return 0;
}
static void knobTo(int g) {
    if (g == 0) { kx = SX[1]; ky = G_CY; }
    else { int s = (g - 1) / 2; kx = SX[s]; ky = (g % 2) ? G_TOP : G_BOT; }
}
// стилус отпущен: рычаг фиксируется в передаче или возвращается в нейтраль
static void snapKnob(void) {
    if (gear != 0) knobTo(gear);
    else { kx = SX[nearSlot(kx)]; ky = G_CY; }
}
static void setGearKnob(int g) { if (g != gear) { gear = g; clutch = 10; } }
static void setGear(int g) { setGearKnob(g); knobTo(g); }

static void carWorld(const Car *c, float *x, float *z, float *tx, float *tz) {
    float qx, qz;
    at(c->z, &qx, &qz, tx, tz);
    float l = c->x * HWD;
    *x = qx - *tz * l;
    *z = qz + *tx * l;
}

static void resetCar(void) {
    pos = 0; speed = 0; rpm = 0; gear = 0; clutch = 0; laps = 0; hit = 0; steerS = 0;
    vx = vz = 0; ci = 0; wA = 0; raceT = 0;
    carX = PX[0]; carZ = PZ[0]; hd = atan2f(TX[0], TZ[0]); camH = hd;
    kx = SX[1]; ky = G_CY;
    for (int i = 0; i < 3; i++) {
        cars[i].p = 7 + i * 8; cars[i].z = cars[i].p;
    }
    cars[0].speed = 70 * DIFV[diff]; cars[1].speed = 82 * DIFV[diff]; cars[2].speed = 64 * DIFV[diff];
    hp = 100; dmgF = 0; wrecked = 0;
    hasGun = 0; gb = 0; ammo = 6; tgt = 0; nitro = 100; nit = 0; nitSw = 0; nitLock = 0; gunK = 0;
    for (int i = 0; i < 3; i++) {
        cars[i].stun = 0; cars[i].hpc = 100; cars[i].out = 0; cars[i].dy = 0; cars[i].mult = 1;
        if (cars[i].bx == 0) cars[i].bx = cars[i].x;
        cars[i].x = cars[i].bx;
    }
    for (int i = 0; i < 7; i++) rcT[i] = 0;
    for (int i = 0; i < 64; i++) fxs[i].l = 0;
    shield = 0;
}
static void applyTheme(void) {
    glClearColor(R5(TH[thIdx].clear), G5(TH[thIdx].clear), B5(TH[thIdx].clear), 31);
}
static void startRace(void) { applyTheme(); resetCar(); state = ST_COUNT; countT = 190; }
static void toMenu(void) { state = ST_MENU; resetCar(); }
static void act(int i) {
    if (i == 0) startRace();
    else if (i == 1) { trkIdx = (trkIdx + 1) % 4; segs = TRK[trkIdx].s; nseg = TRK[trkIdx].n; buildTrack(); resetCar(); }
    else if (i == 2) { thIdx = (thIdx + 1) % 3; applyTheme(); }
    else if (i == 3) carIdx = (carIdx + 1) % 3;
    else { diff = (diff + 1) % 3; resetCar(); }
}
static int place(void) {
    float tp = laps * TOTAL + pos - ((laps == 0 && pos > TOTAL * 0.75f) ? TOTAL : 0);
    int n = 1;
    for (int i = 0; i < 3; i++) if (cars[i].p > tp) n++;
    return n;
}


// ================= звук и музыка (PSG-каналы DS) =================
static int sfxCh = -1, sfxT = 0, chB = -1, chA = -1, chL = -1, chK = -1, kT = 0, leadT = 0, mStep = 0;
static float mAcc = 0;
static void sfx(int kind, int freq, int frames) {
    if (muted) return;
    if (sfxCh >= 0) soundKill(sfxCh);
    sfxCh = kind ? soundPlayNoise((u16)freq, 110, 64) : soundPlayPSG(DutyCycle_50, (u16)freq, 100, 64);
    sfxT = frames;
}
static void voice(int *ch, DutyCycle d, int note, int vol) {
    if (*ch >= 0) soundKill(*ch);
    *ch = -1;
    if (note > 0 && !muted) *ch = soundPlayPSG(d, (u16)(440.0f * exp2f((note - 69) / 12.0f)), vol, 64);
}
static void setMute(void) {
    muted = !muted;
    if (muted) { voice(&chB, DutyCycle_25, 0, 0); voice(&chA, DutyCycle_50, 0, 0); voice(&chL, DutyCycle_25, 0, 0);
                 if (chK >= 0) { soundKill(chK); chK = -1; } if (sfxCh >= 0) { soundKill(sfxCh); sfxCh = -1; } }
}
static int rad = 0;   // радио: 0 SYNTH, 1 TURBO, 2 CHILL, 3 выкл
static float stepF = 6.52f;
static void radSet(int i) {
    rad = (i + 4) % 4; mStep = 0; mAcc = 0;
    static const float BPMS[3] = {138, 156, 100};
    if (rad < 3) stepF = 900.0f / BPMS[rad];
    voice(&chB, DutyCycle_25, 0, 0); voice(&chA, DutyCycle_50, 0, 0); voice(&chL, DutyCycle_25, 0, 0);
}
static void musicTick(void) {     // три песни: SYNTH 138, TURBO 156, CHILL 100 ударов в минуту
    static const u8 CHD[3][4][3] = {
        {{57, 60, 64}, {53, 57, 60}, {48, 52, 55}, {55, 59, 62}},
        {{52, 55, 59}, {48, 52, 55}, {45, 48, 52}, {47, 51, 54}},
        {{60, 64, 67}, {57, 60, 64}, {53, 57, 60}, {55, 59, 62}}};
    static const u8 LDM[3][4][16] = {
        {{81,0,0,81,0,84,0,81,0,79,0,0,76,0,0,0}, {77,0,0,77,0,81,0,77,0,76,0,0,72,0,0,0},
         {79,0,0,79,0,84,0,79,0,76,0,0,72,0,0,0}, {74,0,0,74,0,79,0,74,0,71,0,0,67,0,0,0}},
        {{76,0,79,0,83,0,79,0,76,0,0,74,0,0,0,0}, {72,0,76,0,79,0,76,0,72,0,0,71,0,0,0,0},
         {69,0,72,0,76,0,72,0,69,0,0,67,0,0,0,0}, {71,0,74,0,78,0,74,0,71,0,0,69,0,0,0,0}},
        {{72,0,0,0,76,0,0,0,79,0,0,0,76,0,0,0}, {69,0,0,0,72,0,0,0,76,0,0,0,72,0,0,0},
         {65,0,0,0,69,0,0,0,72,0,0,0,69,0,0,0}, {67,0,0,0,71,0,0,0,74,0,0,0,71,0,0,0}}};
    if (kT > 0 && --kT == 0 && chK >= 0) { soundKill(chK); chK = -1; }
    if (sfxT > 0 && --sfxT == 0 && sfxCh >= 0) { soundKill(sfxCh); sfxCh = -1; }
    if (muted || rad == 3) return;
    mAcc += 1.0f;
    if (mAcc < stepF) return;
    mAcc -= stepF;
    int s = mStep++ & 63, st = s & 15, bar = s >> 4;
    const u8 *c = CHD[rad][bar];
    voice(&chB, DutyCycle_25, (st & 1) ? 0 : c[0] - 24 + (st % 8 == 6 ? 12 : 0), 55);
    voice(&chA, DutyCycle_50, c[st % 3] + 12, 14);
    int l = LDM[rad][bar][st];
    if (l) { voice(&chL, rad == 2 ? DutyCycle_50 : DutyCycle_25, l, 34); leadT = 3; }
    else if (leadT > 0 && --leadT == 0) voice(&chL, DutyCycle_25, 0, 0);
    int kind = (st % 4 == 0) ? 1 : ((st == 4 || st == 12) ? 2 : ((st & 1) ? 0 : 3));
    if (kind) {
        if (chK >= 0) soundKill(chK);
        chK = soundPlayNoise(kind == 1 ? 1800 : (kind == 2 ? 9000 : 16000), kind == 3 ? 35 : 90, 64);
        kT = kind == 1 ? 4 : (kind == 2 ? 5 : 1);
    }
}

// ================= здоровье машины =================
static void hurt(float v, float k) {
    if (state != ST_RACE || shield > 0) return;
    float d = v * 0.55f * k * DIFD[diff];
    if (d > 35) d = 35;
    if (d < 0.5f) return;
    hp -= d; dmgF = 12;
    if (hp <= 0) {
        hp = 0; wrecked = 1; state = ST_DONE; finT = raceT; finPlace = 5; newRec = 0;
        prevBest = recT[trkIdx * 3 + diff]; sfx(1, 2000, 30);
    }
}

// ================= револьвер, бардачок, нитро =================
static void boom(float x, float z) {   // взрыв подбитой машины
    fxSpawn(x, 1.2f, z, 31, 31, 31, 5.0f, 6, 0, 0, 0, 0.6f);
    for (int i = 0; i < 12; i++) {
        float a = (rand() % 628) / 100.0f, r = (rand() % 25) * 0.01f;
        static const u8 FC[3][3] = {{31, 17, 3}, {31, 26, 7}, {27, 6, 2}};
        fxSpawn(x, 0.8f, z, FC[i % 3][0], FC[i % 3][1], FC[i % 3][2], 1.4f + (rand() % 12) * 0.1f, 26 + rand() % 14, cosf(a) * r, 0.05f + (rand() % 12) * 0.01f, sinf(a) * r, 1.2f);
    }
    for (int i = 0; i < 8; i++) {
        float a = (rand() % 628) / 100.0f, r = (rand() % 15) * 0.01f;
        fxSpawn(x, 1.5f, z, 5, 5, 6, 1.6f + (rand() % 14) * 0.1f, 50 + rand() % 30, cosf(a) * r, 0.08f + (rand() % 8) * 0.01f, sinf(a) * r, 1.6f);
    }
    sfx(1, 1500, 30);
    float dx = carX - x, dz = carZ - z;
    if (dx * dx + dz * dz < 49) hurt(14, 1.0f);
}
static void fire(void) {
    if (cd || !hasGun) return;
    if (ammo <= 0) { msg = "EMPTY"; msgT = 60; cd = 30; sfx(0, 120, 6); return; }
    if (cars[tgt].out) { msg = "NO TARGET"; msgT = 60; cd = 20; return; }
    if (cars[tgt].dy > 0) { msg = "NO TARGET"; msgT = 60; cd = 20; return; }
    cd = 25; ammo--; flash = 5; gunK = 1.0f; sfx(1, 9000, 8);
    float wx, wz, a, b;
    carWorld(&cars[tgt], &wx, &wz, &a, &b);
    float d = sqrtf((carX - wx) * (carX - wx) + (carZ - wz) * (carZ - wz));
    if (d > 10) { msg = "TOO FAR"; msgT = 70; }
    else if (rand() % 100 < 85) { cars[tgt].stun = 240; cars[tgt].hpc -= 40; if (cars[tgt].hpc <= 0) { cars[tgt].dy = 120; msg = "WRECKED!"; } else msg = "HIT!"; msgT = 80; }
    else { msg = "MISS"; msgT = 60; }
}
static int uiTap(int x, int y) {
    if (x >= 106 && x <= 134 && y >= 34 && y <= 58 && state != ST_MENU) { inCar ^= 1; sfx(0, 700, 3); return 1; }
    if (x >= 2 && x <= 24 && y >= 118 && y <= 178) { radSet(rad + (y < 148 ? 1 : -1)); sfx(0, 500, 3); return 1; }
    if (x >= 151 && x <= 179 && y >= 55 && y <= 87) {   // тумблер нитро: тап переключает
        if (nitSw) { nitSw = 0; sfx(0, 300, 4); }
        else if (!nitLock && nitro > 0) { nitSw = 1; sfx(0, 600, 4); }
        else sfx(0, 120, 4);
        return 1;
    }
    if (x >= 144 && x <= 186 && y >= 8 && y <= 42) {
        if (hasGun) { hasGun = 0; ammo = 6; gb = 0; sfx(0, 300, 5); }
        else if (gb) { hasGun = 1; gbT = 0; sfx(0, 500, 5); }
        else { gb = 1; gbT = 240; sfx(0, 250, 5); }
        return 1;
    }
    if (hasGun && (x - 225) * (x - 225) + (y - 29) * (y - 29) < 28 * 28) { fire(); return 1; }
    return 0;
}

// кнопки меню (нижний экран)
static const int MB[5][4] = {{48, 51, 160, 19}, {48, 73, 160, 19}, {48, 95, 160, 19}, {48, 117, 160, 19}, {48, 139, 160, 19}};

// ================= ввод и физика =================
static void update(void) {
    scanKeys();
    int held = keysHeld(), down = keysDown();
    touchPosition t = {0};
    if (held & KEY_TOUCH) touchRead(&t);

    if (state == ST_MENU) {
        if (down & KEY_UP) sel = (sel + 4) % 5;
        if (down & KEY_DOWN) sel = (sel + 1) % 5;
        if ((down & KEY_A) || ((down & (KEY_LEFT | KEY_RIGHT)) && sel > 0)) act(sel);
        if (down & KEY_START) startRace();
        if (down & KEY_TOUCH)
            for (int i = 0; i < 5; i++)
                if (t.px >= MB[i][0] && t.px <= MB[i][0] + MB[i][2] && t.py >= MB[i][1] && t.py <= MB[i][1] + MB[i][3]) {
                    sel = i; act(i);
                }
        return;
    }
    if ((down & KEY_START) || (state == ST_DONE && (down & KEY_TOUCH))) { toMenu(); return; }

    if (down & KEY_SELECT) setMute();
    int go = state == ST_RACE;
    if (state == ST_COUNT) {
        if (countT % 60 == 0 && countT > 0) sfx(0, 440, 8);
        if (--countT <= 0) { state = ST_RACE; sfx(0, 880, 14); }
    }
    if (go) raceT++;

    if (hasGun) { if (go && (down & (KEY_L | KEY_R))) fire(); }   // с револьвером L/R стреляют
    else {
        if ((down & KEY_R) && gear < 5) setGear(gear + 1);
        if ((down & KEY_L) && gear > 0) setGear(gear == 6 ? 0 : gear - 1);
    }

    if (clutch > 0) clutch--;
    if (hit > 0) hit--;

    int ui = 0;
    if (down & KEY_TOUCH) ui = uiTap(t.px, t.py);
    if (!(held & KEY_TOUCH)) nitBtn = 0;
    // стилус: руль / рычаг
    if ((held & KEY_TOUCH) && !ui) {
        int wdx = t.px - WCX, wdy = t.py - WCY;
        float wd = sqrtf((float)(wdx * wdx + wdy * wdy));
        if (down & KEY_TOUCH) {
            if (abs(t.px - kx) < 24 && abs(t.py - ky) < 24) grabbed = 2;
            else if (wd < 66) { grabbed = 1; wPhi = atan2f((float)wdy, (float)wdx); }
        } else if (grabbed == 1) {
            float phi = atan2f((float)wdy, (float)wdx);
            wA += wrapA(phi - wPhi);
            wPhi = phi;
            if (wA > 2.1f) wA = 2.1f;
            if (wA < -2.1f) wA = -2.1f;
        } else if (grabbed == 2) {
            moveKnob(t.px, t.py);
            setGearKnob(gearFromKnob());
        }
    } else { if (grabbed == 2) snapKnob(); grabbed = 0; }
    if (grabbed != 1) wA *= 0.86f;
    wheelV = wA / 1.2f;
    if (wheelV > 1) wheelV = 1;
    if (wheelV < -1) wheelV = -1;

    nit = go && (nitSw || (held & KEY_X)) && nitro > 0 && !nitLock;
    if (nit) {
        nitro -= 0.5f;
        if (nitro <= 0) { nitro = 0; nitSw = 0; nitLock = 600; }   // пусто: 10 секунд без восстановления
    } else if (nitLock > 0) nitLock--;
    else nitro = nitro < 99.9f ? nitro + 0.08f : 100;
    if (cd > 0) cd--;
    if (flash > 0) flash--;
    if (dmgF > 0) dmgF--;
    fxStep();
    if (state == ST_DONE && finPlace == 1 && !wrecked && fwN++ % 14 == 0) {   // салют на победе
        static const u8 FW[6][3] = {{31, 8, 8}, {31, 26, 7}, {8, 28, 31}, {12, 31, 12}, {31, 12, 31}, {31, 31, 31}};
        int ci = rand() % 6;
        float bx = carX + sinf(hd) * 30 + (rand() % 44 - 22), bz = carZ + cosf(hd) * 30 + (rand() % 44 - 22), by = 10 + rand() % 14;
        for (int i = 0; i < 20; i++) {
            float th = (rand() % 628) / 100.0f, ph = acosf((rand() % 200 - 100) / 100.0f), sp = 0.28f + (rand() % 10) * 0.01f;
            fxSpawn(bx, by, bz, FW[ci][0], FW[ci][1], FW[ci][2], 0.7f, 55, sinf(ph) * cosf(th) * sp, cosf(ph) * sp, sinf(ph) * sinf(th) * sp, 0)->gv = 0.004f;
        }
        sfx(0, 500 + rand() % 800, 4);
    }
    if (shield > 0) shield--;
    if (msgT > 0) msgT--;
    gunK *= 0.88f;
    if (gbT > 0 && --gbT == 0 && !hasGun) gb = 0;
    if (hasGun && go) {   // автонаводка на ближайшего соперника
        float bd = 1e18f;
        for (int n = 0; n < 3; n++) {
            if (cars[n].out || cars[n].dy > 0) continue;
            float wx, wz, a, b;
            carWorld(&cars[n], &wx, &wz, &a, &b);
            float d = (carX - wx) * (carX - wx) + (carZ - wz) * (carZ - wz);
            if (d < bd) { bd = d; tgt = n; }
        }
    }
    if ((down & KEY_A) && state != ST_MENU) inCar ^= 1;       // A: вид из салона
    int accel = go && (nit || (held & KEY_UP));                // газ: стрелка вверх
    braking = (held & (KEY_DOWN | KEY_B)) != 0;      // тормоз: стрелка вниз (или B)
    steerIn = ((held & KEY_RIGHT) ? 1 : 0) - ((held & KEY_LEFT) ? 1 : 0);

    // положение на трассе
    float best = 1e18f;
    int bi = ci;
    for (int k = -6; k <= 6; k++) {
        int i = (ci + k + MN) % MN;
        float dx = carX - PX[i], dz = carZ - PZ[i], d = dx * dx + dz * dz;
        if (d < best) { best = d; bi = i; }
    }
    ci = bi;
    float ex = carX - PX[ci], ez = carZ - PZ[ci];
    dlat = ex * NX[ci] + ez * NZ[ci];
    float old = pos;
    pos = ((float)ci + (ex * NZ[ci] - ez * NX[ci]) / (STEP * WS)) * STEP;
    while (pos < 0) pos += TOTAL;
    while (pos >= TOTAL) pos -= TOTAL;
    if (old > TOTAL * 0.75f && pos < TOTAL * 0.25f) laps++;
    else if (old < TOTAL * 0.25f && pos > TOTAL * 0.75f && laps > 0) laps--;
    if (state == ST_RACE && laps >= 3) {
        state = ST_DONE; finT = raceT; finPlace = place();
        prevBest = recT[trkIdx * 3 + diff]; newRec = prevBest == 0 || finT < prevBest;
        if (newRec) recT[trkIdx * 3 + diff] = finT;
        sfx(0, finPlace < 4 ? 1047 : 160, 30);
    }

    // ограждение
    float adl = fabsf(dlat);
    if (adl > WALL) {
        float sg = dlat > 0 ? 1.0f : -1.0f, o = adl - WALL;
        carX -= NX[ci] * sg * o;
        carZ -= NZ[ci] * sg * o;
        float vn = vx * NX[ci] + vz * NZ[ci];
        if (vn * sg > 0) {
            vx -= NX[ci] * vn; vz -= NZ[ci] * vn;   // удар об ограждение: почти полная остановка
            vx *= 0.2f; vz *= 0.2f;
            if (!hit) { hit = 20; sfx(1, 3000, 10); hurt(fabsf(vn), 1.0f); }
        }
        adl = WALL;
    }
    float grip = adl < HWD ? 24.0f : (adl < HWD + 1.6f ? 20.0f : 9.0f);
    int onGrass = adl >= HWD + 1.6f;

    // двигатель и коробка
    float fx = sinf(hd), fz = cosf(hd);
    float vf0 = vx * fx + vz * fz;
    int rev = gear == 6;
    float sp = vf0 > 0 ? vf0 * 3.6f : 0, rv = vf0 < 0 ? -vf0 * 3.6f : 0;
    rpm = gear > 0 ? (rev ? rv / 25.0f : sp / (gearTop[gear] * (nit ? 1.25f : 1.0f))) : (accel ? 0.8f : 0.2f);
    if (gear > 0 && clutch == 0) {
        if (rev) {
            if (accel) rv += 0.5f;
            if (rv > 25) rv -= 0.8f;
            sp = sp - 1.5f > 0 ? sp - 1.5f : 0;
        } else {
            float pw = rpm < 0.2f ? 0.35f : (rpm < 0.9f ? 1.0f : (rpm < 1.0f ? (1.0f - rpm) * 10.0f : 0.0f));
            if (accel) sp += gearAcc[gear] * pw * (nit ? 1.7f : 1.0f) * (0.55f + 0.45f * hp / 100.0f);
            else sp -= 0.15f;
            if (rpm > 1.0f) sp -= 0.8f;
            if (rv > 0) rv = rv - 0.3f > 0 ? rv - 0.3f : 0;
        }
    }
    sp -= sp * 0.002f; rv -= rv * 0.002f;
    if (braking) { sp -= 1.2f; rv -= 1.2f; }
    if (onGrass) { sp -= sp * 0.012f; rv -= rv * 0.012f; }
    if (sp < 0) sp = 0;
    if (rv < 0) rv = 0;
    float vfN = (sp - rv) / 3.6f;
    vx += fx * (vfN - vf0);
    vz += fz * (vfN - vf0);

    // руль (стилус + D-pad): плавно, на скорости угол ограничен
    float tg = (float)steerIn + wheelV;
    if (tg > 1) tg = 1;
    if (tg < -1) tg = -1;
    steerS += (tg - steerS) * 0.3f;
    float lim = 26.0f * 2.6f / (vfN * vfN + 1.0f);
    if (lim > 0.5f) lim = 0.5f;
    hd -= vfN * tanf(steerS * lim) / 2.6f / 60.0f;

    // сцепление шин
    float f2x = sinf(hd), f2z = cosf(hd), r2x = -f2z, r2z = f2x;
    float vf2 = vx * f2x + vz * f2z, vl2 = vx * r2x + vz * r2z;
    float gl = grip / 60.0f;
    vl2 -= vl2 > gl ? gl : (vl2 < -gl ? -gl : vl2);
    if (fabsf(vl2) > 2.0f) vf2 -= (vf2 >= 0 ? 1.0f : -1.0f) * fabsf(vl2) * 0.004f;
    if (vf2 < 0 && !rev && rv <= 0) vf2 = 0;
    vx = f2x * vf2 + r2x * vl2;
    vz = f2z * vf2 + r2z * vl2;
    carX += vx / 60.0f;
    carZ += vz / 60.0f;

    // соперники
    for (int n = 0; n < 3; n++) {
        if (cars[n].out) continue;
        if (cars[n].dy > 0) {   // подбитая машина дымит, потом взрывается
            cars[n].dy--; cars[n].speed *= 0.985f;
            float wx, wz, a, b; carWorld(&cars[n], &wx, &wz, &a, &b);
            if (cars[n].dy % 2 == 0) fxSpawn(wx, 1.3f, wz, 7, 7, 8, 0.9f, 40, (rand() % 100 - 50) * 0.0008f, 0.05f, (rand() % 100 - 50) * 0.0008f, 2.0f);
            if (cars[n].dy < 30 && cars[n].dy % 4 == 0) fxSpawn(wx, 1.0f, wz, 31, 18, 3, 0.7f, 18, 0, 0.06f, 0, 1.0f);
            if (cars[n].dy == 0) { cars[n].out = 1; cars[n].p = -1e9f; boom(wx, wz); continue; }
        }
        if (cars[n].stun > 0) cars[n].stun--;
        if (state == ST_RACE && cars[n].dy == 0) {   // характеры: 0 агрессор, 1 осторожный, 2 спринтер
            Car *c = &cars[n]; c->mult = 1;
            if (n == 0) {
                float dzz = fmodf(c->z - pos + TOTAL * 1.5f, TOTAL) - TOTAL / 2;
                if (fabsf(dzz) < 30) { float tx = dlat / HWD; tx = tx > 0.85f ? 0.85f : (tx < -0.85f ? -0.85f : tx); c->x += (tx - c->x) * 0.04f; c->mult = 1.06f; }
            } else if (n == 1) {
                float tx = c->bx;
                for (int o = 0; o < 10; o++) {
                    float d = fmodf(obI[o] * STEP - c->z + TOTAL, TOTAL);
                    float l = (obX[o] - PX[obI[o]]) * NX[obI[o]] + (obZ[o] - PZ[obI[o]]) * NZ[obI[o]];
                    if (d < 30 && fabsf(l / HWD - c->x) < 0.4f) tx = l > 0 ? -0.6f : 0.6f;
                }
                c->x += (tx - c->x) * 0.05f;
            } else {
                float ax, az, atx, atz, bx2, bz2, btx, btz;
                at(c->z, &ax, &az, &atx, &atz); at(fmodf(c->z + 30, TOTAL), &bx2, &bz2, &btx, &btz);
                c->mult = fabsf(atx * btz - atz * btx) < 0.12f ? 1.22f : 0.85f;
            }
        }
        if (state != ST_COUNT) { cars[n].p += (cars[n].stun > 0 ? 0.2f : 1.0f) * cars[n].speed * cars[n].mult * 0.0015f; cars[n].z = fmodf(cars[n].p, TOTAL); }
        float wx, wz, wtx, wtz;
        carWorld(&cars[n], &wx, &wz, &wtx, &wtz);
        float dx = carX - wx, dz = carZ - wz, d = sqrtf(dx * dx + dz * dz);
        if (d < 2.4f && d > 0.01f) {
            float nx = dx / d, nz = dz / d;
            carX += nx * (2.4f - d);
            carZ += nz * (2.4f - d);
            float dv = vx * nx + vz * nz;
            if (dv < 0) { vx *= 0.1f; vz *= 0.1f; }   // столкновение с машиной: остановка
            if (!hit) { hit = 30; sfx(1, 3000, 10); hurt(dv < 0 ? -dv : 0, 1.0f); }
        }
    }
    for (int n = 0; n < 10; n++) {   // препятствия
        float dx = carX - obX[n], dz = carZ - obZ[n], d = sqrtf(dx * dx + dz * dz);
        if (d < 1.8f && d > 0.01f) {
            float nx = dx / d, nz = dz / d;
            carX += nx * (1.8f - d); carZ += nz * (1.8f - d);
            float dv = vx * nx + vz * nz;
            if (dv < 0) { vx *= 0.05f; vz *= 0.05f; }
            if (!hit) { hit = 30; sfx(1, 3000, 10); hurt(dv < 0 ? -dv : 0, 0.7f); }
        }
    }
    for (int n = 0; n < 7; n++) {   // ящики: ремонт (белые) и бонусы (жёлтые)
        if (rcT[n] || (!rcK[n] && hp >= 100)) continue;
        float dx = carX - rcX[n], dz = carZ - rcZ[n];
        if (dx * dx + dz * dz >= 5.76f) continue;
        rcT[n] = 1; msgT = 70; sfx(0, 880, 6);
        if (!rcK[n]) { hp = hp + 30 > 100 ? 100 : hp + 30; msg = "REPAIR +30"; }
        else {
            int q = rand() % 4;
            if (q == 0) { shield = 360; msg = "SHIELD!"; }
            else if (q == 1) { ammo = 6; msg = "AMMO"; }
            else if (q == 2) { nitro = 100; nitLock = 0; msg = "NITRO!"; }
            else { for (int i = 0; i < 3; i++) cars[i].stun = 240; msg = "RIVALS SLOWED"; }
        }
    }
    speed = sqrtf(vx * vx + vz * vz) * 3.6f;
}

// ================= 3D (верхний экран) =================
static float cEx, cEy, cEz, cFx, cFy, cFz, cRx, cRz, cUx, cUy, cUz;

// Поворот камеры делает железо (матрица), процессору остаётся вычесть позицию камеры и перевести в фиксированную запятую.
// 102.4 = 4096 / 40: единица вершины v16 равна 1/40 мира, дальность до 320 единиц влезает в диапазон +-8.
static inline void V(float x, float y, float z) {
    glVertex3v16((v16)((x - cEx) * 102.4f), (v16)((y - cEy) * 102.4f), (v16)((z - cEz) * 102.4f));
}
static void band(int i, int j, float a, float b, u16 c) {
    glColor(c);
    V(PX[i] + NX[i] * a, 0, PZ[i] + NZ[i] * a);
    V(PX[i] + NX[i] * b, 0, PZ[i] + NZ[i] * b);
    V(PX[j] + NX[j] * b, 0, PZ[j] + NZ[j] * b);
    V(PX[j] + NX[j] * a, 0, PZ[j] + NZ[j] * a);
}
static void rail(int i, int j, float o, float h, u16 c) {
    glColor(c);
    V(PX[i] + NX[i] * o, 0, PZ[i] + NZ[i] * o);
    V(PX[i] + NX[i] * o, h, PZ[i] + NZ[i] * o);
    V(PX[j] + NX[j] * o, h, PZ[j] + NZ[j] * o);
    V(PX[j] + NX[j] * o, 0, PZ[j] + NZ[j] * o);
}
static void box(float cx, float cy, float cz, float fx, float fz, float hw, float h, float hl, int r, int g, int b) {
    float rx = -fz, rz = fx, v[8][3];
    for (int k = 0; k < 8; k++) {
        float sx = (k & 1) ? hw : -hw, sy = (k & 2) ? h : 0, sz = (k & 4) ? hl : -hl;
        v[k][0] = cx + rx * sx + fx * sz;
        v[k][1] = cy + sy;
        v[k][2] = cz + rz * sx + fz * sz;
    }
    static const u8 f[5][4] = {{0,1,3,2},{4,5,7,6},{0,4,6,2},{1,5,7,3},{2,3,7,6}};
    static const int sh[5] = {80, 80, 62, 62, 100};
    for (int q = 0; q < 5; q++) {
        glColor(RGB15(r * sh[q] / 100, g * sh[q] / 100, b * sh[q] / 100));
        for (int k = 0; k < 4; k++) V(v[f[q][k]][0], v[f[q][k]][1], v[f[q][k]][2]);
    }
}
static void cone(float x, float z, float y0, float y1, float r, u16 c) {
    static const float bx[4] = {-1, 1, 1, -1}, bz[4] = {-1, -1, 1, 1};
    glColor(c);
    for (int k = 0; k < 4; k++) {
        int n = (k + 1) & 3;
        V(x + bx[k] * r, y0, z + bz[k] * r);
        V(x + bx[n] * r, y0, z + bz[n] * r);
        V(x, y1, z);
        V(x, y1, z);
    }
}
static int br2(int v);
// Дымка вдали: цвета предметов смешиваются с цветом горизонта по расстоянию (целые числа, без дробных).
static int fgR = 20, fgG = 24, fgB = 30;
static inline int fgi(int v, int f, int t) { return v + (((f - v) * t) >> 5); }
static inline u16 fogc(u16 c, int t) { return RGB(fgi(R5(c), fgR, t), fgi(G5(c), fgG, t), fgi(B5(c), fgB, t)); }
static void boxF(float cx, float cy, float cz, float fx, float fz, float hw, float h, float hl, int r, int g, int b, int t) {
    box(cx, cy, cz, fx, fz, hw, h, hl, fgi(r, fgR, t), fgi(g, fgG, t), fgi(b, fgB, t));
}
// Тень под машиной и красные стоп-сигналы сзади
static void carDeco(float x, float z, float tx, float tz, int mi) {
    // стоп-сигналы посажены на заднюю стенку каждой модели (координаты из данных моделей), тень не шире кузова
    static const float LT[3][5] = {{0.56f, 0.53f, 0.67f, -2.055f, 0.13f}, {0.62f, 0.54f, 0.66f, -2.045f, 0.15f}, {0.27f, 0.48f, 0.62f, -2.09f, 0.11f}};
    float rx = -tz, rz = tx;
    glColor(RGB(5, 5, 7));
    V(x - tx * 1.95f - rx * 0.8f, 0.06f, z - tz * 1.95f - rz * 0.8f); V(x - tx * 1.95f + rx * 0.8f, 0.06f, z - tz * 1.95f + rz * 0.8f);
    V(x + tx * 1.95f + rx * 0.8f, 0.06f, z + tz * 1.95f + rz * 0.8f); V(x + tx * 1.95f - rx * 0.8f, 0.06f, z + tz * 1.95f - rz * 0.8f);
    glColor(RGB(31, 3, 3));
    for (int s2 = -1; s2 <= 1; s2 += 2) {
        float cx = x + tx * LT[mi][3] + rx * LT[mi][0] * s2, cz = z + tz * LT[mi][3] + rz * LT[mi][0] * s2, hw = LT[mi][4];
        V(cx - rx * hw, LT[mi][1], cz - rz * hw); V(cx + rx * hw, LT[mi][1], cz + rz * hw);
        V(cx + rx * hw, LT[mi][2], cz + rz * hw); V(cx - rx * hw, LT[mi][2], cz - rz * hw);
    }
}
static void tree(float x, float z, float hgt, u16 c, int ft, int two) {   // ствол-плашка лицом к камере и крона
    glColor(fogc(RGB(12, 8, 4), ft));
    V(x - cRx * 0.3f, 0, z - cRz * 0.3f); V(x + cRx * 0.3f, 0, z + cRz * 0.3f);
    V(x + cRx * 0.3f, 2.0f, z + cRz * 0.3f); V(x - cRx * 0.3f, 2.0f, z - cRz * 0.3f);
    cone(x, z, 1.6f, hgt + 1.5f, 2.3f, fogc(c, ft));
    if (two) cone(x, z, hgt * 0.5f + 1.5f, hgt + 3.4f, 1.5f, fogc(RGB(br2(R5(c)), br2(G5(c)), br2(B5(c))), ft));   // ближние ёлки двухъярусные
}
static unsigned hsh(unsigned i) {
    i *= 2654435761u; i ^= i >> 15; i *= 2246822519u; i ^= i >> 13;
    return i;
}
static void drawModel(const Model *m, float x, float z, float fx, float fz, int r, int g, int b) {
    float rx = -fz, rz = fx;
    for (int i = 0; i < m->nt; i++) {
        int sh = m->s[i], k = m->k[i];
        int cr = k == 0 ? r : (k == 1 ? 4 : 3), cg = k == 0 ? g : (k == 1 ? 7 : 3), cb = k == 0 ? b : (k == 1 ? 12 : 4);
        glColor(RGB15(cr * sh / 100, cg * sh / 100, cb * sh / 100));
        for (int j = 0; j < 4; j++) {
            const s16 *q = m->v + m->t[i * 3 + (j > 2 ? 2 : j)] * 3;
            float lx = q[0] * 0.01f, ly = q[1] * 0.01f, lz = q[2] * 0.01f;
            V(x + rx * lx + fx * lz, ly, z + rz * lx + fz * lz);
        }
    }
}
static void drawCrate(int n) {
    int i = rcI[n];
    box(rcX[n], 0, rcZ[n], TX[i], TZ[i], 0.6f, 1.0f, 0.6f, 31, rcK[n] ? 24 : 31, rcK[n] ? 2 : 31);
    box(rcX[n], 0.4f, rcZ[n], TX[i], TZ[i], 0.62f, 0.2f, 0.34f, 31, 3, 3);
    box(rcX[n], 0.4f, rcZ[n], TX[i], TZ[i], 0.34f, 0.2f, 0.62f, 31, 3, 3);
}
static void drawObst(int n) {
    int i = obI[n];
    if (n & 1) {
        box(obX[n], 0, obZ[n], TX[i], TZ[i], 0.55f, 1.2f, 0.55f, 26, 3, 3);
        box(obX[n], 0.45f, obZ[n], TX[i], TZ[i], 0.58f, 0.3f, 0.58f, 29, 29, 29);
    } else {
        box(obX[n], 0, obZ[n], TX[i], TZ[i], 0.5f, 1.1f, 0.5f, 31, 13, 0);
    }
}

// Экранные (2D) слои HUD поверх 3D. Какое направление глубины у ортогональной проекции, мы не знаем наверняка,
// поэтому каждый слой рисуется дважды: с глубиной z1 и с противоположной -z1. В любом из двух вариантов одна копия
// оказывается ближе всего и лежит поверх мира, а порядок слоёв между собой сохраняется (меньшее z = ближе).
static inline float zmap(float L, int pass) { float z1 = 0.5f - 0.5f * L; return pass ? -z1 : z1; }
static void sq(float x, float y, float w, float h, float z, u16 c0, u16 c1) {
    const float k = 1.0f / 32.0f;
    for (int p = 0; p < 2; p++) {
        float zz = zmap(z, p);
        glColor(c0); glVertex3f(x * k, y * k, zz);
        glColor(c0); glVertex3f((x + w) * k, y * k, zz);
        glColor(c1); glVertex3f((x + w) * k, (y + h) * k, zz);
        glColor(c1); glVertex3f(x * k, (y + h) * k, zz);
    }
}
// Небо и горы: четырёхугольники в перспективе на большой глубине d (в единицах 1/40 мира): мир всегда ближе.
static inline void skyv(float sx, float sy, float d) {
    glVertex3v16((v16)((sx - 128.0f) / 128.0f * d * 0.89935f * 4096.0f), (v16)((96.0f - sy) / 96.0f * d * 0.67451f * 4096.0f), (v16)(-d * 4096.0f));
}
static void skyq(float x, float y, float w, float h, float d, u16 c0, u16 c1) {
    glColor(c0); skyv(x, y, d); glColor(c0); skyv(x + w, y, d); glColor(c1); skyv(x + w, y + h, d); glColor(c1); skyv(x, y + h, d);
}
static float gtz = -0.5f;   // глубина текста: тень чуть дальше, чем буквы
static void gtext(const char *s, int x, int y, int sc, u16 col) {
    for (int i = 0; s[i]; i++) {
        const u8 *r = glyphRows(s[i]);
        if (!r) continue;
        for (int j = 0; j < 5; j++) {
            int k = 0;
            while (k < 3) {   // соседние пиксели строки склеиваем в один прямоугольник
                if (!(r[j] & (4 >> k))) { k++; continue; }
                int k2 = k;
                while (k2 + 1 < 3 && (r[j] & (4 >> (k2 + 1)))) k2++;
                sq((float)(x + i * 4 * sc + k * sc), (float)(y + j * sc), (float)((k2 - k + 1) * sc), (float)sc, gtz, col, col);
                k = k2 + 1;
            }
        }
    }
}
static void gtextc(const char *s, int cx, int y, int sc, u16 col) {
    int x = cx - (tlen(s) * 4 * sc - sc) / 2;
    int sh = sc >= 5 ? 3 : 1;   // тень: у мелких надписей 1 пиксель, у крупных 3
    gtz = -0.49f; gtext(s, x + sh, y + sh, sc, RGB(0, 0, 0));
    gtz = -0.5f; gtext(s, x, y, sc, col);
}
static void fmtTime(char *buf, int frames) {
    int s = frames / 60;
    snprintf(buf, 16, "%d:%02d.%d", s / 60, s % 60, (frames % 60) * 10 / 60);
}

static void tri(float ax, float ay, float bx, float by, float cx, float cy, float z, u16 c) {
    const float k = 1.0f / 32.0f;
    glColor(c);
    for (int p = 0; p < 2; p++) {
        float zz = zmap(z, p);
        glVertex3f(ax * k, ay * k, zz); glVertex3f(bx * k, by * k, zz); glVertex3f(cx * k, cy * k, zz); glVertex3f(cx * k, cy * k, zz);
    }
}
static void fdisc(float cx, float cy, float r, float z, u16 c) {
    for (int i = 0; i < 12; i++) {
        float a0 = i * PI_F / 6, a1 = (i + 1) * PI_F / 6;
        tri(cx, cy, cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, z, c);
    }
}
static void drawGun(void) {      // револьвер в руке (ваша модель), отдача при выстреле
    float ca = cosf(-1.15f), sa = sinf(-1.15f), tilt = 0.25f + gunK * 0.45f, cb = cosf(tilt), sb = sinf(tilt);
    float cx = 200 - gunK * 8, cy = 150 + gunK * 6, S = 90;
    for (int i = 0; i < GUNM.nt; i++) {
        float X[3], Y[3], Zv[3];
        for (int j = 0; j < 3; j++) {
            const s16 *p = GUNM.v + GUNM.t[i * 3 + j] * 3;
            float x = p[0] * 0.001f, y = p[1] * 0.001f, z = p[2] * 0.001f;
            float xr = x * ca + z * sa, zd = -x * sa + z * ca;
            float yr = y * cb - zd * sb, zr = y * sb + zd * cb;
            X[j] = cx + xr * S; Y[j] = cy - yr * S; Zv[j] = -0.25f + zr * 0.12f;
        }
        int sh = GUNM.s[i];
        glColor(GUNM.k[i] ? RGB15(17 * sh / 100, 10 * sh / 100, 4 * sh / 100) : RGB15(14 * sh / 100, 15 * sh / 100, 19 * sh / 100));
        for (int p = 0; p < 2; p++)
            for (int j = 0; j < 4; j++) glVertex3f(X[j > 2 ? 2 : j] / 32.0f, Y[j > 2 ? 2 : j] / 32.0f, zmap(Zv[j > 2 ? 2 : j], p));
    }
}
static void drawDone(void) {
    u16 white = RGB(31, 31, 31), gold = RGB(31, 26, 4);
    char buf[24];
    gtextc(wrecked ? "CRASH" : "FINISH", 128, 24, 5, wrecked ? RGB(31, 8, 8) : gold);
    if (finPlace == 1) {            // кубок
        u16 dk = RGB(24, 18, 0);
        sq(96, 60, 64, 8, 0.2f, gold, gold); sq(99, 68, 58, 8, 0.2f, gold, gold);
        sq(104, 76, 48, 8, 0.2f, gold, gold); sq(112, 84, 32, 6, 0.2f, gold, gold);
        sq(84, 62, 12, 4, 0.2f, gold, gold); sq(84, 62, 4, 18, 0.2f, gold, gold); sq(84, 76, 12, 4, 0.2f, gold, gold);
        sq(160, 62, 12, 4, 0.2f, gold, gold); sq(168, 62, 4, 18, 0.2f, gold, gold); sq(160, 76, 12, 4, 0.2f, gold, gold);
        sq(122, 90, 12, 12, 0.2f, dk, dk); sq(106, 102, 44, 8, 0.2f, dk, dk);
        sq(102, 64, 5, 18, 0.1f, RGB(31, 31, 24), RGB(31, 31, 24));
        gtextc("1", 128, 66, 4, RGB(14, 9, 0));
    } else if (finPlace < 4) {      // серебряная или бронзовая монета
        int s = finPlace == 2;
        u16 rim = s ? RGB(11, 12, 15) : RGB(10, 5, 1), mid = s ? RGB(24, 25, 28) : RGB(26, 15, 6), in = s ? RGB(29, 30, 31) : RGB(30, 19, 9);
        fdisc(128, 84, 36, 0.2f, rim); fdisc(128, 84, 32, 0.15f, mid); fdisc(128, 84, 25, 0.1f, in);
        snprintf(buf, sizeof buf, "%d", finPlace);
        gtextc(buf, 128, 69, 6, s ? RGB(12, 13, 16) : RGB(12, 6, 1));
    } else {                        // проигрыш
        gtextc("YOU LOSE", 128, 56, 5, RGB(31, 8, 8));
        fdisc(128, 108, 24, 0.2f, RGB(14, 14, 15));
        sq(118, 98, 5, 8, 0.1f, RGB(1, 1, 2), RGB(1, 1, 2)); sq(133, 98, 5, 8, 0.1f, RGB(1, 1, 2), RGB(1, 1, 2));
        sq(122, 114, 12, 3, 0.1f, RGB(1, 1, 2), RGB(1, 1, 2)); sq(118, 117, 4, 3, 0.1f, RGB(1, 1, 2), RGB(1, 1, 2)); sq(134, 117, 4, 3, 0.1f, RGB(1, 1, 2), RGB(1, 1, 2));
    }
    if (finPlace == 1) gtextc("GOLD CUP!", 128, 124, 3, gold);
    else if (finPlace == 2) gtextc("SILVER", 128, 124, 3, RGB(27, 28, 31));
    else if (finPlace == 3) gtextc("BRONZE", 128, 124, 3, RGB(28, 17, 7));
    else if (wrecked) gtextc("CAR WRECKED", 128, 134, 3, RGB(31, 8, 8));
    else { snprintf(buf, sizeof buf, "PLACE %d", finPlace); gtextc(buf, 128, 134, 3, white); }
    fmtTime(buf, finT); gtextc(buf, 128, 148, 3, white);
    if (newRec) gtextc("NEW RECORD!", 128, 166, 2, RGB(12, 31, 12));
    else { char b2[16]; fmtTime(b2, prevBest); snprintf(buf, sizeof buf, "BEST %s", b2); gtextc(buf, 128, 166, 2, RGB(24, 24, 26)); }
    gtextc("TAP FOR MENU", 128, 182, 1, white);
}
static int br2(int v) { v += 2; return v > 31 ? 31 : v; }

static void render3D(void) {
    const Theme *th = &TH[thIdx];
    fgR = R5(th->skyHor); fgG = G5(th->skyHor); fgB = B5(th->skyHor);

    // камера
    if (state == ST_MENU) {
        menuAng += 0.008f;
        cEx = carX + sinf(menuAng) * 11.0f; cEy = 3.2f; cEz = carZ + cosf(menuAng) * 11.0f;
        float lx = carX - cEx, ly = 1.0f - cEy, lz = carZ - cEz;
        float l = sqrtf(lx * lx + ly * ly + lz * lz);
        cFx = lx / l; cFy = ly / l; cFz = lz / l;
        camH = atan2f(cFx, cFz);
    } else if (inCar) {
        camH = hd;
        float cfx = sinf(hd), cfz = cosf(hd);
        cEx = carX + cfx * 0.25f; cEy = 1.2f + (hit ? sinf(hit * 2.0f) * 0.05f : 0.0f); cEz = carZ + cfz * 0.25f;
        float lx = cfx * 14.0f, ly = 1.15f - cEy, lz = cfz * 14.0f;
        float l = sqrtf(lx * lx + ly * ly + lz * lz);
        cFx = lx / l; cFy = ly / l; cFz = lz / l;
    } else {
        camH += wrapA(hd - camH) * 0.1f;
        float cfx = sinf(camH), cfz = cosf(camH);
        cEx = carX - cfx * 8.5f;
        cEy = 3.5f + (hit ? sinf(hit * 2.0f) * 0.12f : 0.0f);
        cEz = carZ - cfz * 8.5f;
        float lx = carX + cfx * 14.0f - cEx, ly = 1.3f - cEy, lz = carZ + cfz * 14.0f - cEz;
        float l = sqrtf(lx * lx + ly * ly + lz * lz);
        cFx = lx / l; cFy = ly / l; cFz = lz / l;
    }
    float rr = sqrtf(cFx * cFx + cFz * cFz);
    cRx = -cFz / rr; cRz = cFx / rr;
    cUx = -cRz * cFy; cUy = cRz * cFx - cRx * cFz; cUz = cRx * cFy;

    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_NONE | POLY_ID(0));

    // небо и горы: перспектива, глубина больше, чем у любого предмета мира (d=7, 5 и 3.5 единиц)
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(68, 256.0 / 192.0, 0.02, 8.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBegin(GL_QUADS);
    skyq(0, 0, 256, 76, 7.0f, th->skyTop, th->skyHor);
    skyq(0, 76, 256, 70, 7.0f, th->skyHor, th->skyHor);   // дымка до самого низа: за дальней точкой трассы нет чёрного
    int off = (int)(camH * 90.0f);
    if (thIdx == 2) {   // звёзды ночью
        for (int q = 0; q < 30; q++) {
            unsigned hh = hsh((unsigned)(q * 7 + 1));
            float sx = (float)(((int)(hh & 255) + 256 - ((int)(camH * 20.0f) & 255)) & 255), sy = (float)((hh >> 8) % 60);
            skyq(sx, sy, 1.5f, 1.5f, 6.6f, RGB(31, 31, 31), RGB(31, 31, 31));
        }
    }
    u16 farM = fogc(th->mount, 16);
    for (int m = -1; m < 7; m++) {   // дальний хребет: светлее и выше, лежит в дымке
        float bx = (float)(((m * 58 - off / 2 + 20) % 372 + 372) % 372) - 70.0f;
        float hgt = 30.0f + (float)((m * 5 + 1) % 4) * 6.0f;
        glColor(farM);
        skyv(bx, 92.0f, 6.2f); skyv(bx + 80, 92.0f, 6.2f); skyv(bx + 40, 92.0f - hgt, 6.2f); skyv(bx + 40, 92.0f - hgt, 6.2f);
    }
    {   // солнце/луна
        static const u16 sunC[3] = {RGB(31, 30, 14), RGB(31, 16, 6), RGB(26, 28, 31)};
        static const float sunY[3] = {12, 34, 10};
        float sxp = (float)((((300 - off) % 368) + 368) % 368) - 56.0f;
        skyq(sxp, sunY[thIdx], 18, 18, 5.8f, sunC[thIdx], sunC[thIdx]);
    }
    for (int m = -1; m < 8; m++) {   // ближние горы стоят на линии горизонта
        float bx = (float)(((m * 46 - off) % 368 + 368) % 368) - 56.0f;
        float hgt = 20.0f + (float)((m * 7 + 3) % 5) * 5.0f;
        glColor(th->mount);
        skyv(bx, 92.0f, 5.0f); skyv(bx + 60, 92.0f, 5.0f); skyv(bx + 30, 92.0f - hgt - 12.0f, 5.0f); skyv(bx + 30, 92.0f - hgt - 12.0f, 5.0f);
    }
    {   // облака
        static const u16 clC[3] = {RGB(31, 31, 31), RGB(31, 24, 21), RGB(6, 7, 13)};
        for (int c = 0; c < 4; c++) {
            float cxp = (float)((((c * 97 + 20) - (int)(camH * 40.0f)) % 336 + 336) % 336) - 40.0f;
            float cyp = 10.0f + (float)((c * 13) % 5) * 7.0f;
            skyq(cxp, cyp, 34, 5, 4.0f, clC[thIdx], clC[thIdx]);
            skyq(cxp + 6, cyp - 3, 20, 4, 4.0f, clC[thIdx], clC[thIdx]);
        }
    }
    glEnd();

    // мир
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(68, 256.0 / 192.0, 0.02, 8.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    {   // камера: строки матрицы R, U, -F (в 20.12), колонки подряд
        m4x4 cm;
        cm.m[0] = (int)(cRx * 4096.0f);  cm.m[1] = (int)(cUx * 4096.0f);  cm.m[2] = (int)(-cFx * 4096.0f);  cm.m[3] = 0;
        cm.m[4] = 0;                     cm.m[5] = (int)(cUy * 4096.0f);  cm.m[6] = (int)(-cFy * 4096.0f);  cm.m[7] = 0;
        cm.m[8] = (int)(cRz * 4096.0f);  cm.m[9] = (int)(cUz * 4096.0f);  cm.m[10] = (int)(-cFz * 4096.0f); cm.m[11] = 0;
        cm.m[12] = 0; cm.m[13] = 0; cm.m[14] = 0; cm.m[15] = 4096;
        glMultMatrix4x4(&cm);
    }
    glBegin(GL_QUADS);

    int i0 = ci;
    for (int k = -3; k < 13; k++) {
        int i = (i0 + k + MN * 2) % MN, j = (i + 1) % MN;
        int st = (i >> 1) & 1;
        int ft = k < 3 ? 0 : (k - 2) * 27 / 10;   // дымка нарастает с расстоянием
        if (ft > 27) ft = 27;
        u16 rd = fogc(i == 0 ? RGB(31, 31, 31) : th->road[st], ft), gr = fogc(th->grass[st], ft);
        u16 cb = fogc(st ? RGB(31, 31, 31) : RGB(28, 4, 4), ft);
        band(i, j, HWD + 1.6f, WALL, gr);
        band(i, j, -WALL, -HWD - 1.6f, gr);
        u16 go = fogc(th->grass[1], ft);   // дальняя трава за ограждением, чтобы за обочиной не было пустоты
        band(i, j, WALL, WALL + 70.0f, go);
        band(i, j, -WALL - 70.0f, -WALL, go);
        band(i, j, -HWD - 1.6f, -HWD, cb);
        band(i, j, HWD, HWD + 1.6f, cb);
        band(i, j, -HWD, -0.25f, rd);
        band(i, j, 0.25f, HWD, rd);
        band(i, j, -0.25f, 0.25f, (i == 0 || (i & 3) < 2) ? fogc(RGB(30, 30, 30), ft) : rd);
        u16 rl = fogc(((i >> 2) & 1) ? RGB(26, 4, 4) : RGB(30, 30, 30), ft);
        rail(i, j, WALL, 1.1f, rl);
        rail(i, j, -WALL, 1.1f, rl);
        for (int n = 0; n < 10; n++) if (obI[n] == i) drawObst(n);
        for (int n = 0; n < 7; n++) if (rcI[n] == i && !rcT[n]) drawCrate(n);

        for (int s = -1; s <= 1; s += 2) {
            unsigned h = hsh((unsigned)(i * 2 + (s > 0)));
            if ((i & 1) == 0 && (h & 7) < 3) {
                float o = HWD + 16 + (h >> 4 & 15), w = 4 + (h >> 8 & 7), hg = 6 + (h >> 12 & 15);
                u16 c = th->bld[(h >> 16) & 3];
                boxF(PX[i] + NX[i] * s * o, 0, PZ[i] + NZ[i] * s * o, TX[i], TZ[i], w, hg, w, R5(c), G5(c), B5(c), ft);
            } else if ((h & 7) < 6) {
                float o = HWD + 9 + (h >> 4 & 7);
                tree(PX[i] + NX[i] * s * o, PZ[i] + NZ[i] * s * o, 7 + (h >> 8 & 3), th->tree[(h >> 12) & 1], ft, k < 7);
            }
            if (((h >> 20) & 7) == 0) {   // кусты у ограждения
                float o = WALL + 2.2f + (float)((h >> 22) & 3);
                u16 bc = th->tree[1];
                boxF(PX[i] + NX[i] * s * o, 0, PZ[i] + NZ[i] * s * o, TX[i], TZ[i], 0.9f, 0.9f, 1.2f,
                    br2(R5(bc)), br2(G5(bc)), br2(B5(bc)), ft);
            }
            if (i % 8 == 0) {   // фонарь
                float o = WALL + 1.2f;
                float lx = PX[i] + NX[i] * s * o, lz = PZ[i] + NZ[i] * s * o;
                boxF(lx, 0, lz, TX[i], TZ[i], 0.15f, 6.0f, 0.15f, 8, 8, 9, ft);
                float hx = lx - NX[i] * s * 0.9f, hz = lz - NZ[i] * s * 0.9f;   // плафон над дорогой, прикреплён к столбу
                box(hx, 6.0f, hz, TX[i], TZ[i], 1.0f, 0.3f, 0.3f, R5(th->lamp), G5(th->lamp), B5(th->lamp));
                int dim = (th == &TH[2]) ? 30 : (th == &TH[1]) ? 16 : 0;
                if (dim) {   // пятно света на дороге
                    float gx = PX[i] + NX[i] * s * (HWD - 3.5f), gz = PZ[i] + NZ[i] * s * (HWD - 3.5f);
                    glColor(RGB(R5(th->lamp) * dim / 100 + 2, G5(th->lamp) * dim / 100 + 2, B5(th->lamp) * dim / 100 + 1));
                    V(gx - NX[i] * 3 - TX[i] * 3, 0.08f, gz - NZ[i] * 3 - TZ[i] * 3);
                    V(gx + NX[i] * 3 - TX[i] * 3, 0.08f, gz + NZ[i] * 3 - TZ[i] * 3);
                    V(gx + NX[i] * 3 + TX[i] * 3, 0.08f, gz + NZ[i] * 3 + TZ[i] * 3);
                    V(gx - NX[i] * 3 + TX[i] * 3, 0.08f, gz - NZ[i] * 3 + TZ[i] * 3);
                }
            }
        }
        if (i == 6) {           // трибуны у старта
            for (int s = -1; s <= 1; s += 2) {
                float o = WALL + 7.0f, gx = PX[i] + NX[i] * s * o, gz = PZ[i] + NZ[i] * s * o;
                box(gx, 0, gz, TX[i], TZ[i], 2.5f, 2.4f, 9.0f, 14, 14, 16);
                box(PX[i] + NX[i] * s * (o + 3.2f), 0, PZ[i] + NZ[i] * s * (o + 3.2f), TX[i], TZ[i], 1.0f, 5.2f, 9.0f, 9, 9, 12);
                for (int q = -1; q <= 1; q++)
                    box(gx + TX[i] * q * 5.6f, 2.4f, gz + TZ[i] * q * 5.6f, TX[i], TZ[i], 2.3f, 0.5f, 2.6f,
                        q == 0 ? 29 : (q < 0 ? 26 : 6), q == 0 ? 29 : (q < 0 ? 4 : 8), q == 0 ? 29 : (q < 0 ? 4 : 27));
            }
        }
        if (i == 0) {           // стартовая арка
            box(PX[0] + NX[0] * (-HWD - 2.5f), 0, PZ[0] + NZ[0] * (-HWD - 2.5f), TX[0], TZ[0], 0.45f, 9, 0.45f, 29, 29, 29);
            box(PX[0] + NX[0] * (HWD + 2.5f), 0, PZ[0] + NZ[0] * (HWD + 2.5f), TX[0], TZ[0], 0.45f, 9, 0.45f, 29, 29, 29);
            box(PX[0], 8.2f, PZ[0], TX[0], TZ[0], HWD + 2.9f, 0.9f, 0.4f, 26, 3, 3);   // выше и тоньше, чтобы не закрывала обзор на старте
        }
    }

    // соперники
    for (int n = 0; n < 3; n++) {
        if (cars[n].out) continue;
        float ds = cars[n].z - pos;
        if (ds < -TOTAL / 2) ds += TOTAL;
        if (ds > TOTAL / 2) ds -= TOTAL;
        if (ds > -15 && ds < 95) {
            float wx, wz, wtx, wtz;
            carWorld(&cars[n], &wx, &wz, &wtx, &wtz);
            if (ds < 22) { carDeco(wx, wz, wtx, wtz, (carIdx + 1 + n) % 3); drawModel(&CARM[(carIdx + 1 + n) % 3], wx, wz, wtx, wtz, cars[n].r, cars[n].g, cars[n].b); }
            else box(wx, 0, wz, wtx, wtz, 1.0f, 1.0f, 2.1f, cars[n].r, cars[n].g, cars[n].b);   // далеко: простая коробка
        }
    }
    // игрок
    if (!inCar || state == ST_MENU) carDeco(carX, carZ, sinf(hd), cosf(hd), carIdx);
    if (!inCar || state == ST_MENU) drawModel(&CARM[carIdx], carX, carZ, sinf(hd), cosf(hd), PAINT[carIdx][0], hit ? 8 : PAINT[carIdx][1], hit ? 0 : PAINT[carIdx][2]);
    for (int i = 0; i < 64; i++) if (fxs[i].l > 0) {   // частицы-плашки лицом к камере
        const Fx *f = &fxs[i];
        float k = 1.0f - (float)f->l / f->L, sz = f->s * (1.0f + k * f->gr) * 0.5f, dim = 1.0f - 0.6f * k;
        glColor(RGB15((int)(f->r * dim), (int)(f->g * dim), (int)(f->b * dim)));
        V(f->x - cRx * sz - cUx * sz, f->y - cUy * sz, f->z - cRz * sz - cUz * sz);
        V(f->x + cRx * sz - cUx * sz, f->y - cUy * sz, f->z + cRz * sz - cUz * sz);
        V(f->x + cRx * sz + cUx * sz, f->y + cUy * sz, f->z + cRz * sz + cUz * sz);
        V(f->x - cRx * sz + cUx * sz, f->y + cUy * sz, f->z - cRz * sz + cUz * sz);
    }
    glEnd();

    // HUD поверх 3D
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 8, 6, 0, 1, -1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBegin(GL_QUADS);
    char buf[24];
    u16 white = RGB(31, 31, 31), gold = RGB(31, 26, 4);
    if (state == ST_MENU) {
        gtextc("RACER DS", 128, 34, 6, gold);
        gtextc("3D RACING", 128, 74, 3, white);
    } else {
        sq(0, 0, 256, 18, 0.2f, RGB(1, 2, 5), RGB(4, 6, 12)); sq(0, 18, 256, 1, 0.2f, RGB(12, 16, 26), RGB(12, 16, 26));   // шапка HUD
        snprintf(buf, sizeof buf, "LAP %d/3", laps + 1 > 3 ? 3 : laps + 1);
        gtext(buf, 6, 6, 2, white);
        fmtTime(buf, raceT);
        gtext(buf, 256 - 6 - tlen(buf) * 8 + 2, 6, 2, white);
        if (state == ST_COUNT) { snprintf(buf, sizeof buf, "%d", (countT + 59) / 60); gtextc(buf, 128, 62, 12, gold); }
        if (state == ST_RACE && raceT < 50) gtextc("GO!", 128, 70, 9, RGB(10, 31, 10));
        if (hasGun && state != ST_DONE) {
                        drawGun();
        }
        if (msgT > 0 && state == ST_RACE) gtextc(msg, 128, 130, 3, RGB(31, 10, 10));
        if (inCar && state != ST_MENU) {   // салон: крыша, стойки, торпедо, зеркало
            u16 dk = RGB(1, 2, 2), dg = RGB(3, 4, 5), li = RGB(8, 10, 13);
            sq(0, 0, 256, 11, 0.4f, dk, dk); sq(0, 0, 24, 40, 0.4f, dk, dk); sq(0, 40, 14, 100, 0.4f, dk, dk);
            sq(232, 0, 24, 40, 0.4f, dk, dk); sq(242, 40, 14, 100, 0.4f, dk, dk);
            sq(0, 150, 256, 42, 0.4f, dg, dg); sq(0, 150, 256, 2, 0.38f, li, li);
            sq(102, 11, 52, 15, 0.38f, dg, dg); sq(104, 13, 48, 11, 0.36f, RGB(9, 12, 16), RGB(9, 12, 16));
            snprintf(buf, sizeof buf, "%d", (int)speed); gtextc(buf, 128, 164, 3, RGB(31, 26, 4));
            gtextc("KM/H", 128, 182, 1, RGB(18, 20, 23));
        }
        if (state != ST_DONE || wrecked) {   // полоска ХП
            u16 hc = hp > 60 ? RGB(8, 28, 12) : hp > 30 ? RGB(31, 26, 3) : RGB(31, 8, 8);
            gtext("HP", 6, 24, 1, white);
            sq(20, 23, 66, 10, 0.1f, RGB(0, 0, 0), RGB(0, 0, 0));
            sq(22, 25, 62, 6, 0.05f, RGB(8, 8, 9), RGB(8, 8, 9));
            if (hp > 0) sq(22, 25, 62.0f * hp / 100.0f, 6, 0.02f, hc, hc);
            if (shield > 0) gtext("SHIELD", 92, 24, 1, RGB(15, 26, 31));
        }
        if (hp < 30 && hp > 0 && (state == ST_RACE || state == ST_COUNT))   // дым из-под капота
            for (int n = 0; n < 6; n++) {
                float k = fmodf(raceT * 0.012f + n / 6.0f, 1.0f);
                int g = 12 + (int)(8 * (1 - k)), sz = 6 + (int)(12 * k);
                sq(122 + n * 3 - 8 + (int)(10 * sinf(n * 2.1f + raceT * 0.05f)), 140 - 50 * k, sz, sz, 0.12f, RGB(g, g, g), RGB(g, g, g));
            }
        if (dmgF > 0 && state == ST_RACE) {   // красная рамка при ударе
            u16 rc = RGB(dmgF * 2 + 7, 0, 0);
            sq(0, 0, 256, 6, 0.3f, rc, rc); sq(0, 186, 256, 6, 0.3f, rc, rc); sq(0, 6, 6, 180, 0.3f, rc, rc); sq(250, 6, 6, 180, 0.3f, rc, rc);
        }
        if (state == ST_DONE) drawDone();
    }
    glEnd();
}

// ================= нижний экран =================
static const char *MENU_TXT[1] = {"START"};

static void drawMenu(void) {
    int o = ((int)(menuAng * 300.0f)) % 16;
    for (int y = 0; y < H; y += 8) rect(botBuf, 0, y, W, 8, RGB(4 + (y >> 5), 5 + (y >> 5), 9 + (y >> 4)));
    for (int i = -2; i < 34; i++)
        for (int j = 0; j < 2; j++)
            if (((i + j) & 1) == 0) rect(botBuf, i * 8 + o, j * 8, 8, 8, RGB(26, 27, 30));
    rect(botBuf, 0, 16, W, 3, RGB(26, 4, 4));
    rect(botBuf, 0, 19, W, 2, RGB(3, 3, 6));
    textOut(botBuf, "MENU", 128, 28, 3, RGB(31, 26, 2));
    char l1[24], l2[24], l3[24], l4[24];
    snprintf(l1, sizeof l1, "TRACK: %s", TRK[trkIdx].name);
    snprintf(l2, sizeof l2, "THEME: %s", TH[thIdx].name);
    snprintf(l3, sizeof l3, "CAR: %s", CN[carIdx]);
    snprintf(l4, sizeof l4, "LEVEL: %s", DIFN[diff]);
    const char *tx[5] = {MENU_TXT[0], l1, l2, l3, l4};
    for (int i = 0; i < 5; i++) {
        const int *m = MB[i];
        rect(botBuf, m[0] - 3, m[1] - 3, m[2] + 6, m[3] + 6, sel == i ? RGB(31, 26, 2) : RGB(3, 3, 6));
        rect(botBuf, m[0] - 1, m[1] - 1, m[2] + 2, m[3] + 2, RGB(15, 16, 21));
        rect(botBuf, m[0], m[1], m[2], m[3], i == 0 ? RGB(22, 4, 4) : RGB(10, 11, 16));
        rect(botBuf, m[0], m[1], m[2], 3, i == 0 ? RGB(29, 10, 10) : RGB(15, 16, 21));
        textc(botBuf, tx[i], 128, m[1] + m[3] / 2 - (i == 0 ? 5 : 3), i == 0 ? 2 : 1, RGB(31, 31, 31));
    }
    for (int i = 0; i < 3; i++) {   // превью тем: небо и трава
        int x = 108 + i * 20, r = (i == thIdx) ? 7 : 5;
        disc(botBuf, x, 174, r + 1, i == thIdx ? RGB(31, 26, 2) : RGB(3, 3, 6));
        disc(botBuf, x, 174, r - 1, TH[i].skyHor);
        rect(botBuf, x - (r - 2), 174, 2 * (r - 2) + 1, r - 2, TH[i].grass[0]);
    }
    textc(botBuf, "TAP OR D-PAD + A", 128, 186, 1, RGB(20, 21, 26));
    textc(botBuf, "BUILD 6", 228, 186, 1, RGB(12, 13, 18));   // метка сборки: видно, какая версия запущена
}

// руль: спрайт из картинки, поворот вокруг центра (обратное отображение, фиксированная точка 8.8)
static void drawWheel(float ang) {
    int c = (int)(cosf(ang) * 256.0f), s = (int)(sinf(ang) * 256.0f);
    for (int dy = -65; dy < 65; dy++) {
        int bx = -65 * c + dy * s, by = 65 * s + dy * c;
        u16 *row = botBuf + (WCY + dy) * W + (WCX - 65);
        for (int dx = 0; dx < 130; dx++, bx += c, by -= s) {
            int u = (bx >> 8) + 65, v = (by >> 8) + 65;
            if ((unsigned)u < 130 && (unsigned)v < 130) {
                u16 p = COCKPIT_WHEEL[v * 130 + u];
                if (p) row[dx] = p;
            }
        }
    }
}
static void ndl(int cx, int cy, float deg, int len, u16 c) {
    float a = deg * (PI_F / 180.0f);
    thick(botBuf, cx, cy, cx + (int)(cosf(a) * len), cy + (int)(sinf(a) * len), 1, c);
}

static void drawCockpit(void) {
    char buf[16];
    memcpy(botBuf, COCKPIT_BG, sizeof(botBuf));   // фон — ваша картинка кабины

    float sp = speed / 160.0f; if (sp < 0) sp = 0; if (sp > 1) sp = 1;
    ndl(31, 31, 158.0f + 224.0f * sp, 18, RGB(31, 5, 5));
    disc(botBuf, 31, 31, 3, RGB(3, 3, 6));
    float fuel = 1.0f - raceT / 18000.0f; if (fuel < 0.1f) fuel = 0.1f;   // топливо только для вида
    ndl(84, 32, 185.0f + 168.0f * fuel, 17, RGB(31, 27, 2));
    disc(botBuf, 84, 32, 3, RGB(3, 3, 6));

    snprintf(buf, sizeof buf, "%c", gear == 6 ? 'R' : (gear == 0 ? 'N' : '0' + gear));
    textOut(botBuf, buf, 124, 12, 5, clutch ? RGB(26, 10, 4) : RGB(31, 27, 2));
    snprintf(buf, sizeof buf, "%d", place());
    textOut(botBuf, buf, 134, 44, 2, RGB(31, 6, 6));
    float rr = (rpm > 1.1f ? 1.1f : rpm) / 1.1f;
    rect(botBuf, 108, 54, 38, 2, RGB(2, 2, 4));
    rect(botBuf, 108, 54, (int)(38 * rr), 2, rr > 0.9f ? RGB(31, 4, 4) : (rr > 0.7f ? RGB(31, 26, 2) : RGB(6, 26, 8)));


    // миникарта: сетка, трасса, соперники — кружки
    for (int k = -24; k <= 24; k += 6) {
        int h = (int)sqrtf((float)(27 * 27 - k * k));
        line(botBuf, 225 + k, 29 - h, 225 + k, 29 + h, RGB(1, 8, 3));
        hline(botBuf, 29 + k, 225 - h, 225 + h, RGB(1, 8, 3));
    }
    for (int i = 0; i < MN; i++) {
        int j = (i + 1) % MN;
        line(botBuf, mapX[i] - 1, mapY[i], mapX[j] - 1, mapY[j], RGB(2, 3, 5));
        line(botBuf, mapX[i] + 2, mapY[i], mapX[j] + 2, mapY[j], RGB(2, 3, 5));
        line(botBuf, mapX[i], mapY[i] - 1, mapX[j], mapY[j] - 1, RGB(2, 3, 5));
        line(botBuf, mapX[i], mapY[i] + 2, mapX[j], mapY[j] + 2, RGB(2, 3, 5));
    }
    for (int i = 0; i < MN; i++) {
        int j = (i + 1) % MN;
        line(botBuf, mapX[i], mapY[i], mapX[j], mapY[j], RGB(17, 18, 23));
        line(botBuf, mapX[i] + 1, mapY[i], mapX[j] + 1, mapY[j], RGB(17, 18, 23));
        line(botBuf, mapX[i], mapY[i] + 1, mapX[j], mapY[j] + 1, RGB(17, 18, 23));
    }
    disc(botBuf, mapX[0], mapY[0], 2, RGB(31, 31, 31));
    for (int n = 0; n < 3; n++) {
        if (cars[n].out) continue;
        int idx = ((int)(cars[n].z / STEP)) % MN;
        disc(botBuf, mapX[idx], mapY[idx], 3, RGB(2, 2, 4));
        disc(botBuf, mapX[idx], mapY[idx], 2, RGB(cars[n].r, cars[n].g, cars[n].b));
    }
    int pi = ((int)(pos / STEP)) % MN;
    disc(botBuf, mapX[pi], mapY[pi], 4, RGB(2, 2, 4));
    disc(botBuf, mapX[pi], mapY[pi], 3, RGB(31, 28, 0));

    drawWheel(wA);

    // подсветка выбранной передачи и шарик рычага
    for (int s = 0; s < 3; s++) {
        int g1 = 1 + s * 2, g2 = s < 2 ? 2 + s * 2 : 6;
        char a[2] = {(char)('1' + s * 2), 0}, d[2] = {s < 2 ? (char)('2' + s * 2) : 'R', 0};
        if (gear == g1) textOut(botBuf, a, SX[s], D_TOP, 2, RGB(31, 26, 0));
        if (gear == g2) textOut(botBuf, d, SX[s], D_BOT, 2, RGB(31, 26, 0));
    }
    disc(botBuf, kx + 2, ky + 2, 9, RGB(2, 2, 4));
    disc(botBuf, kx, ky, 8, RGB(13, 14, 19));
    disc(botBuf, kx - 2, ky - 2, 5, RGB(19, 20, 25));
    disc(botBuf, kx - 3, ky - 3, 2, RGB(29, 29, 31));

    // бардачок: тап — открыть, ещё тап — взять револьвер (L/R стреляют, автонаводка), ещё тап — вернуть
    rect(botBuf, 144, 8, 42, 34, RGB(5, 6, 9));
    rect(botBuf, 144, 8, 42, 1, RGB(14, 15, 20)); rect(botBuf, 144, 41, 42, 1, RGB(14, 15, 20));
    rect(botBuf, 144, 8, 1, 34, RGB(14, 15, 20)); rect(botBuf, 185, 8, 1, 34, RGB(14, 15, 20));
    if (!gb) { rect(botBuf, 158, 35, 14, 3, RGB(19, 20, 25));  }
    else {
        rect(botBuf, 146, 10, 38, 30, RGB(1, 1, 2));
        if (hasGun) textc(botBuf, "PUT BACK", 165, 22, 1, RGB(31, 26, 0));
        else {   // револьвер в бардачке
            rect(botBuf, 155, 20, 20, 4, RGB(15, 16, 20)); rect(botBuf, 169, 17, 6, 3, RGB(11, 12, 15));
            disc(botBuf, 164, 23, 4, RGB(10, 11, 14)); rect(botBuf, 156, 24, 6, 10, RGB(17, 9, 3));
        }
    }
    // тумблер нитро: хромированный рычаг с красной откидной крышкой на петле справа
    {
        u16 ch = RGB(24, 25, 28), hi = RGB(31, 31, 31), sh = RGB(10, 10, 13);
        u16 rd = nitLock ? RGB(14, 2, 2) : RGB(27, 4, 4), rl = nitLock ? RGB(19, 5, 5) : RGB(31, 14, 14);
        rect(botBuf, 154, 74, 22, 10, ch); rect(botBuf, 155, 75, 20, 8, RGB(2, 2, 4)); rect(botBuf, 156, 76, 18, 1, RGB(6, 6, 9));   // плита
        rect(botBuf, 158, 71, 12, 6, ch); rect(botBuf, 158, 71, 12, 1, hi); rect(botBuf, 158, 76, 12, 1, sh); rect(botBuf, 160, 72, 8, 3, sh);   // гайка
        int tp = nitSw ? 58 : 64;   // рычаг: вверху при включении
        rect(botBuf, 163, tp + 2, 3, 70 - tp, ch); rect(botBuf, 163, tp + 2, 1, 70 - tp, hi);
        disc(botBuf, 164, tp + 2, 2, ch); disc(botBuf, 164, tp + 1, 1, RGB(31, 8, 8));
        if (nitSw) {   // крышка откинута вправо
            rect(botBuf, 167, 58, 9, 4, rd); rect(botBuf, 167, 58, 9, 1, rl);
            rect(botBuf, 171, 62, 4, 14, rd); rect(botBuf, 171, 62, 1, 14, rl);
            rect(botBuf, 167, 64, 4, 6, rd);
        } else {       // крышка закрыта, рычаг виден сквозь красную шашечку
            for (int yy = 61; yy < 73; yy++) for (int xx = 157; xx < 172; xx++) if (((xx + yy) & 1) == 0) rect(botBuf, xx, yy, 1, 1, rd);
            rect(botBuf, 157, 60, 15, 3, rd); rect(botBuf, 157, 60, 15, 1, rl);
            rect(botBuf, 157, 61, 1, 12, rd); rect(botBuf, 171, 61, 1, 12, rd);
        }
        disc(botBuf, 175, 77, 2, RGB(2, 2, 4)); disc(botBuf, 175, 77, 1, ch);   // винт петли
        rect(botBuf, 153, 87, 24, 3, RGB(2, 2, 4));
        if (hasGun) for (int i = 0; i < 6; i++) rect(botBuf, 146 + i * 6, 46, 4, 5, i < ammo ? RGB(31, 26, 0) : RGB(6, 6, 9));
        if (nitLock) rect(botBuf, 153, 87, (int)(24 * (600 - nitLock) / 600), 3, RGB(28, 5, 5));
        else rect(botBuf, 153, 87, (int)(24 * nitro / 100), 3, nit ? RGB(31, 26, 2) : RGB(6, 18, 31));
    }
    // радио: вертикальная панель внизу слева, как кнопки стеклоподъёмника (верх: следующая песня, низ: предыдущая)
    rect(botBuf, 2, 118, 22, 60, RGB(3, 3, 6)); rect(botBuf, 3, 119, 20, 58, RGB(6, 6, 9));
    rect(botBuf, 5, 121, 16, 15, RGB(10, 10, 13)); rect(botBuf, 5, 160, 16, 15, RGB(10, 10, 13));
    for (int q = 0; q < 5; q++) {
        rect(botBuf, 13 - q, 125 + q * 2, 1 + q * 2, 2, RGB(24, 25, 28));
        rect(botBuf, 13 - q, 171 - q * 2, 1 + q * 2, 2, RGB(24, 25, 28));
    }
    rect(botBuf, 5, 139, 16, 19, RGB(2, 6, 4));
    { char nb[2] = {rad < 3 ? (char)('1' + rad) : '-', 0}; textc(botBuf, nb, 13, 143, 2, rad < 3 ? RGB(10, 31, 16) : RGB(12, 12, 14)); }
    if (hasGun) {   // цель автонаводки на мини-карте
        int ti = ((int)(cars[tgt].z / STEP)) % MN, tx = mapX[ti], ty = mapY[ti];
        line(botBuf, tx - 8, ty, tx - 4, ty, RGB(31, 31, 31)); line(botBuf, tx + 4, ty, tx + 8, ty, RGB(31, 31, 31));
        line(botBuf, tx, ty - 8, tx, ty - 4, RGB(31, 31, 31)); line(botBuf, tx, ty + 4, tx, ty + 8, RGB(31, 31, 31));
    }
}

static volatile int vbl = 0;
static void onVbl(void) { vbl++; }

int main(void) {
    lcdMainOnTop();
    soundEnable();

    videoSetMode(MODE_0_3D);
    glInit();
    glClearPolyID(63);
    glClearDepth(GL_MAX_DEPTH);
    glEnable(GL_ANTIALIAS);   // сглаживание краёв полигонов
    glViewport(0, 0, 255, 191);

    videoSetModeSub(MODE_5_2D);
    vramSetBankC(VRAM_C_SUB_BG);
    int bg = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    botVram = (u16 *)bgGetGfxPtr(bg);

    buildTrack();
    applyTheme();
    resetCar();

    irqSet(IRQ_VBLANK, onVbl);
    irqEnable(IRQ_VBLANK);
    int lastV = vbl;
    while (1) {
        int steps = vbl - lastV; lastV = vbl;   // если кадр не уложился в 1/60 с, шаги игры догоняют время
        if (steps < 1) steps = 1;
        if (steps > 3) steps = 3;
        for (int q = 0; q < steps; q++) { update(); musicTick(); }
        if (state == ST_MENU) drawMenu(); else drawCockpit();
        render3D();
        glFlush(0);
        swiWaitForVBlank();
        DC_FlushRange(botBuf, sizeof(botBuf));
        dmaCopy(botBuf, botVram, sizeof(botBuf));
    }
    return 0;
}
