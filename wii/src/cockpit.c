// Wii-Cockpit: 3D-Menue mit Live-Daten vom Raspberry Pi. Das Bild rechnet die Wii.
// Daten laufen ueber freie Sektoren vor der ersten Partition des "USB-Sticks":
//   64 Wuensche (wie main.c) | 65 Live-Daten vom Pi | 66 Lebenszeichen der Wii | 67 Einstellungen der Lounge
// Geschrieben wird nur, wo schon die Kennung des Pi steht.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <malloc.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <sdcard/wiisd_io.h>
#include <ogc/usbstorage.h>
#include <ogc/conf.h>
#include <fat.h>
#include <dirent.h>
#include <png.h>
#include "programme.h"
#include <ogc/lwp_watchdog.h>
#include "schrift.h"

#ifdef DISK_NEU
#define IO(f, ...) usb->f(usb, ##__VA_ARGS__)
#else
#define IO(f, ...) usb->f(__VA_ARGS__)
#endif

asm(".section .rodata\n.balign 32\n.globl schrift_bin\nschrift_bin:\n.incbin \"schrift.bin\"\n.balign 32\n.text\n");
extern const u8 schrift_bin[];

typedef struct { f32 x, y, z; } V3;
typedef struct { u8 r, g, b; } F3;

// ---------------------------------------------------------------- Verbindung zum Pi (eigener Thread)
static DISC_INTERFACE *usb = (DISC_INTERFACE *)&__io_usbstorage;
static u8 buf[512] ATTRIBUTE_ALIGN(32);
static struct { char uhr[12], datum[16], ip[20]; int temp, cpu, ram, wlan, frei, gesamt, an, nr, netz; } neu, jetzt;   // netz: 1 da, 0 weg, -999 unbekannt
#ifdef DEMO
#define LAUFWERK __io_wiisd
#else
#define LAUFWERK __io_usbstorage
#endif
static mutex_t schloss;
static volatile int verbunden;       // 0 sucht, 1 da, 2 kein Pi
static volatile char auftrag;        // 'P' oder 'A'
static volatile char antwort;        // 0, 'W' wartet, 'K' PC kopiert, 'O' ok, 'X' keine Antwort
static volatile int pi_weg, schluss;

// ---- Lounge: Menues weg, nur der Hintergrund. Die Einstellungen liegen in Sektor 67.
enum { SEIDE, PUNKTE, LAVA, BLASEN, STERNE, POLAR, THEMEN };
enum { FARBEN = 9, TEMPI = 9, MAXZAHL = 14 };
typedef struct { u8 thema, farbe, tempo, zahl, uhr, schoner, deck, verlauf, tropf, klar, sprache; } Lounge;   // tropf: 1 + Tropfen Perchlorethylen, klar: 1 + Stufe, 0 = noch nie eingestellt, sprache: 0 wie die Wii, 1 Deutsch, 2 Englisch
static Lounge lo = {LAVA, 0, 4, 9, 0, 1, 10, 0, 6, 3};     // deck: Deckkraft 1 bis 10
static volatile int lo_sichern, lo_an;       // lo_an: 0 aus, 1 Lounge, 2 Bildschirmschoner

static bool sektor(int nr, const char *kennung) { return IO(readSectors, nr, 1, buf) && !memcmp(buf, kennung, 16); }

static bool wunsch(u8 w) {
	if (!sektor(64, "WIISTICK-SCHALT1")) return false;
	buf[16] = w;
	buf[17] = 'B';
	return IO(writeSectors, 64, 1, buf);
}

static void lounge_laden(void) {
	if (!sektor(67, "WIISTICK-LOUNGE1")) return;
	Lounge l;
	memcpy(&l, buf + 16, sizeof l);
	if (l.tropf < 1 || l.tropf > 11) l.tropf = 6;
	if (l.sprache > 2) l.sprache = 0;
	if (l.klar < 1 || l.klar > 5) l.klar = 3;
	if (l.thema < THEMEN && l.farbe < FARBEN && l.tempo < TEMPI && l.zahl >= 1 && l.zahl <= MAXZAHL && l.uhr < 2 && l.schoner < 2 && l.deck >= 1 && l.deck <= 10 && l.verlauf < 2) lo = l;
}

static void lounge_schreiben(void) {         // nur auf dem Stick des Pi, und nur wenn der Platz leer oder unserer ist
	if (!sektor(64, "WIISTICK-SCHALT1") || !IO(readSectors, 67, 1, buf)) return;
	if (memcmp(buf, "WIISTICK-LOUNGE1", 16)) for (int i = 0; i < 512; i++) if (buf[i]) return;
	memcpy(buf, "WIISTICK-LOUNGE1", 16);
	memcpy(buf + 16, &lo, sizeof lo);
	IO(writeSectors, 67, 1, buf);
}

static int zahl(const char *t, const char *name) { const char *p = strstr(t, name); return p ? atoi(p + strlen(name)) : -999; }

static void wort(const char *t, const char *name, char *ziel, int n) {
	const char *p = strstr(t, name);
	if (!p) return;
	p += strlen(name);
	while (*p && *p != ';' && --n > 0) *ziel++ = *p++;
	*ziel = 0;
}

static void daten_lesen(void) {
	if (!sektor(65, "WIISTICK-DATEN01")) return;
	buf[511] = 0;
	const char *t = (const char *)buf + 16;
	if (!strstr(t, ";uhr=")) return;
	LWP_MutexLock(schloss);
	wort(t, ";uhr=", neu.uhr, sizeof neu.uhr);
	wort(t, ";datum=", neu.datum, sizeof neu.datum);
	neu.ip[0] = 0; wort(t, ";ip=", neu.ip, sizeof neu.ip); neu.netz = zahl(t, ";netz=");
	neu.temp = zahl(t, ";temp="); neu.cpu = zahl(t, ";cpu="); neu.ram = zahl(t, ";ram=");
	neu.wlan = zahl(t, ";wlan="); neu.frei = zahl(t, ";frei="); neu.gesamt = zahl(t, ";gesamt=");
	neu.an = zahl(t, ";an="); neu.nr = zahl(t, ";nr=");
	LWP_MutexUnlock(schloss);
}

static void *app_thread(void *arg) {      // nur fuer die Vorfuehrung: liest von der SD-Karte
	apps_lesen((DISC_INTERFACE *)&LAUFWERK);
	while (!schluss) { apps_laden(); usleep(50000); }
	return NULL;
}

#ifndef DEMO
static void *pi_thread(void *arg) {
	(void)app_thread;
	bool gesendet = false;
	u64 seit = 0, puls = 0;
	int fehl = 0, versuche = 0;
	while (!schluss) {
		if (lade_nr >= 0) apps_laden();
		if (verbunden != 1) {
			if (IO(startup) && IO(isInserted)) {
				if (sektor(64, "WIISTICK-SCHALT1")) { lounge_laden(); verbunden = 1; }
				else if (++versuche > 12) verbunden = 2;
				if (verbunden) apps_lesen(usb);
			} else if (++versuche > 12) verbunden = 2;
		} else if (auftrag && !gesendet) {
			gesendet = wunsch(auftrag);
			seit = gettime();
			antwort = gesendet ? 'W' : 'X';
			if (!gesendet) auftrag = 0;
		} else if (!auftrag && gesendet) {   // abgebrochen
			wunsch(0);
			gesendet = false;
		} else if (gesendet && antwort != 'O') {
			if (sektor(64, "WIISTICK-SCHALT1")) {
				if (buf[17] == 'O') antwort = 'O';
				else if (buf[17] == 'K') antwort = 'K';
				else if (antwort == 'W' && diff_sec(seit, gettime()) > 20) {
					wunsch(0);
					gesendet = false; auftrag = 0; antwort = 'X';
				}
			}
			seit = antwort == 'O' ? gettime() : seit;
		} else if (antwort == 'O') {         // warten, bis der Pi vom USB verschwindet
			fehl = sektor(64, "WIISTICK-SCHALT1") ? 0 : fehl + 1;
			if (fehl >= 5 || diff_sec(seit, gettime()) > 45) pi_weg = 1;
		} else {
			if (lo_sichern) { lo_sichern = 0; lounge_schreiben(); }
			if (!puls || diff_sec(puls, gettime()) >= (lo_an ? 60 : 5)) {   // in der Lounge selten, schont die Karte
				if (sektor(66, "WIISTICK-PULS001")) {
					++*(u32 *)(buf + 16);
					IO(writeSectors, 66, 1, buf);
				}
				puls = gettime();
			}
			daten_lesen();
		}
		for (int i = 0; i < 10 && lade_nr < 0; i++) usleep(50000);
	}
	return NULL;
}
#endif

// ---------------------------------------------------------------- Grafik-Grundlagen
static GXRModeObj *modus;
static void *bilder[2];
static int welches;
static f32 BREIT = 640;              // 854 bei 16:9
static Mtx sicht;
static Mtx44 proj3, proj2;
static GXTexObj schrift;

static GXColor F(F3 f, f32 a) { return (GXColor){f.r, f.g, f.b, (u8)(a < 0 ? 0 : a > 1 ? 255 : a * 255)}; }
static F3 misch(F3 a, F3 b, f32 t) { return (F3){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

static const F3 WEISS = {244, 248, 255}, GRAU = {158, 176, 206}, CYAN = {72, 206, 255}, VIOLETT = {150, 96, 255},
	GRUEN = {104, 232, 164}, ROT = {255, 104, 116}, GELB = {255, 200, 92};

// Farbwelten der Lounge: oben, unten. Nummer 0 = jedes Thema in seinen eigenen Farben
static const struct { const char *name[2]; F3 oben, unten; } farben[FARBEN] = {
	{{"Original", "Original"}, {0, 0, 0}, {0, 0, 0}},
	{{"Ozean", "Ocean"}, {40, 110, 255}, {40, 235, 215}},
	{{"Wald", "Forest"}, {24, 150, 110}, {180, 240, 80}},
	{{"Gold", "Gold"}, {214, 96, 30}, {255, 214, 90}},
	{{"Kirschblüte", "Cherry blossom"}, {200, 90, 220}, {255, 170, 200}},
	{{"Eis", "Ice"}, {110, 140, 255}, {220, 245, 255}},
	{{"Neon", "Neon"}, {255, 30, 170}, {40, 230, 255}},
	{{"Glut", "Embers"}, {150, 20, 40}, {255, 110, 30}},
	{{"RGB-Verlauf", "RGB blend"}, {0, 0, 0}, {0, 0, 0}},
};
static const char *themen[THEMEN][2] = {{"Seidenband", "Silk ribbon"}, {"Punktemeer", "Sea of dots"}, {"Lavalampe", "Lava lamp"}, {"Seifenblasen", "Soap bubbles"}, {"Sternenflug", "Star flight"}, {"Polarlicht", "Northern lights"}};
static const f32 tempi[TEMPI] = {0.25f, 0.5f, 0.75f, 1, 1.5f, 2, 3, 4.5f, 6};
static const f32 lavatempi[TEMPI] = {1, 2, 3, 4.5f, 6, 7.5f, 9, 10.5f, 12};      // ab 3.3: Stufe 5 so schnell wie frueher 9
static V3 zieht[6] = {{196, 62, 190}, {255, 122, 66}, {150, 96, 255}, {72, 206, 255}, {24, 20, 62}, {7, 9, 26}};   // Lava oben/unten, uebrige oben/unten
static F3 lavao, lavau, obenf, untenf, himmelm, himmelr;       // aktuelle Farben, weich nachgefuehrt
static f32 menge = 9;                        // aktuelle Anzahl, weich nachgefuehrt
static f32 fokus, fx, fy;                    // A halten: alles treibt zum Zeiger

static f32 rgb1(f32 h) { return 20 + 235 * fmaxf(0, fminf(1, 0.5f + 0.95f * cosf(h * 6.2832f))); }
static F3 rgb(f32 h) { return (F3){rgb1(h), rgb1(h - 0.3333f), rgb1(h - 0.6667f)}; }      // kraeftige Farben fuer den RGB-Verlauf

static F3 zieh(V3 *v, F3 z, f32 t) {
	v->x += (z.r - v->x) * t; v->y += (z.g - v->y) * t; v->z += (z.b - v->z) * t;
	return (F3){v->x + 0.5f, v->y + 0.5f, v->z + 0.5f};
}

static void farben_nachziehen(int nr, f32 zeit, f32 t) {
	F3 o = farben[nr].oben, u = farben[nr].unten;
	if (nr == FARBEN - 1) { o = rgb(zeit * 0.025f); u = rgb(zeit * 0.025f + 0.12f); }   // einmal rund in 40 Sekunden
	lavao = zieh(&zieht[0], nr ? o : (F3){196, 62, 190}, t); lavau = zieh(&zieht[1], nr ? u : (F3){255, 122, 66}, t);
	obenf = zieh(&zieht[2], nr ? o : VIOLETT, t); untenf = zieh(&zieht[3], nr ? u : CYAN, t);
	F3 h = misch(o, u, 0.35f), schwarz = {4, 4, 8};      // der Himmel zieht dunkel mit
	himmelm = zieh(&zieht[4], nr ? misch(schwarz, h, 0.24f) : (F3){24, 20, 62}, t);
	himmelr = zieh(&zieht[5], nr ? misch(schwarz, h, 0.08f) : (F3){7, 9, 26}, t);
}

static f32 anteil(int i, f32 n) { return fminf(1, fmaxf(0, n - i)); }   // blendet Nummer i ein und aus

static const F3 seitenfarbe[SEITEN] = {{72, 206, 255}, {150, 130, 255}, {255, 176, 92}, {104, 232, 164}};

static void bild_start(void) {
	modus = VIDEO_GetPreferredMode(NULL);
	if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
		BREIT = 854;
		modus->viWidth = 678;
		modus->viXOrigin = (VI_MAX_WIDTH_NTSC - 678) / 2;
	}
	for (int i = 0; i < 2; i++) bilder[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(modus));
	VIDEO_Configure(modus);
	VIDEO_ClearFrameBuffer(modus, bilder[0], COLOR_BLACK);
	VIDEO_SetNextFramebuffer(bilder[0]);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (modus->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();
	void *fifo = MEM_K0_TO_K1(memalign(32, 512 * 1024));
	memset(fifo, 0, 512 * 1024);
	GX_Init(fifo, 512 * 1024);
	GX_SetCopyClear((GXColor){6, 8, 20, 255}, GX_MAX_Z24);
	GX_SetViewport(0, 0, modus->fbWidth, modus->efbHeight, 0, 1);
	GX_SetScissor(0, 0, modus->fbWidth, modus->efbHeight);
	GX_SetDispCopySrc(0, 0, modus->fbWidth, modus->efbHeight);
	u32 zeilen = GX_SetDispCopyYScale(GX_GetYScaleFactor(modus->efbHeight, modus->xfbHeight));
	GX_SetDispCopyDst(modus->fbWidth, zeilen);
	GX_SetCopyFilter(modus->aa, modus->sample_pattern, GX_TRUE, modus->vfilter);
	GX_SetFieldMode(modus->field_rendering, modus->viHeight == 2 * modus->xfbHeight ? GX_ENABLE : GX_DISABLE);
	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetDispCopyGamma(GX_GM_1_0);
	GX_SetCullMode(GX_CULL_NONE);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
	GX_SetNumTevStages(1);
	GX_SetNumChans(1);
	DCFlushRange((void *)schrift_bin, 512 * 512);
	GX_InitTexObj(&schrift, (void *)schrift_bin, 512, 512, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
	GX_LoadTexObj(&schrift, GX_TEXMAP0);
	GX_InvalidateTexAll();
	guOrtho(proj2, 0, 480, 0, BREIT, 0, 100);
	guPerspective(proj3, 45, BREIT / 480.0f, 0.1f, 100);
	Mtx tm;
	guMtxIdentity(tm);
	GX_LoadTexMtxImm(tm, GX_TEXMTX0, GX_MTX2x4);
}

// Last: wie viel der Zeit eines Bildes Prozessor und Grafik zusammen brauchen, geglaettet. Ueber 100 % faellt ein Bild aus.
static f32 last_p, last_b;
static void bild_zeigen(void) {
	static u64 los;
	GX_DrawDone();
	f32 fertig = los ? ticks_to_microsecs(diff_ticks(los, gettime())) : 0;
	welches ^= 1;
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetColorUpdate(GX_TRUE);
	GX_CopyDisp(bilder[welches], GX_TRUE);
	GX_Flush();
	VIDEO_SetNextFramebuffer(bilder[welches]);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	u64 jetzt_t = gettime();
	f32 ganz = los ? ticks_to_microsecs(diff_ticks(los, jetzt_t)) : 0, soll = (modus->viTVMode >> 2) == VI_PAL ? 20000 : 16683;
	los = jetzt_t;
	if (ganz > 1000) { last_p += (fertig / soll * 100 - last_p) * 0.04f; last_b += (1e6f / ganz - last_b) * 0.04f; }
}

// Eigene Matrizen in einfachem C
static void mal(Mtx a, Mtx b, Mtx z) {
	Mtx t;
	for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++)
		t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (j == 3 ? a[i][3] : 0);
	memcpy(z, t, sizeof t);
}

static V3 normal(V3 v) { f32 l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z); return (V3){v.x / l, v.y / l, v.z / l}; }
static V3 kreuz(V3 a, V3 b) { return (V3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

static void kamera(Mtx m, V3 o, V3 ziel) {
	V3 z = normal((V3){o.x - ziel.x, o.y - ziel.y, o.z - ziel.z}), x = normal(kreuz((V3){0, 1, 0}, z)), y = kreuz(z, x), r[3] = {x, y, z};
	for (int i = 0; i < 3; i++) {
		m[i][0] = r[i].x; m[i][1] = r[i].y; m[i][2] = r[i].z;
		m[i][3] = -(r[i].x * o.x + r[i].y * o.y + r[i].z * o.z);
	}
}

static void lage3d(Mtx m, f32 gr, f32 w, f32 x, f32 y, f32 z) {   // Groesse, Drehung um die Hochachse, Ort
	f32 c = cosf(w) * gr, s = sinf(w) * gr;
	Mtx t = {{c, 0, s, x}, {0, gr, 0, y}, {-s, 0, c, z}};
	memcpy(m, t, sizeof t);
}

enum { FLACH, TEXT, LICHT };
static void art(int a) {
	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	if (a == LICHT) GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
	else GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	if (a == TEXT) {
		GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
		GX_SetNumTexGens(1);
		GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
		GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
		GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
		GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	} else {
		GX_SetNumTexGens(0);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	}
	if (a == LICHT) GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0 | GX_LIGHT1, GX_DF_CLAMP, GX_AF_NONE);
	else GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
}

static void mischen(bool additiv) { GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, additiv ? GX_BL_ONE : GX_BL_INVSRCALPHA, GX_LO_CLEAR); }

static void punkt(f32 x, f32 y, f32 z, GXColor c) { GX_Position3f32(x, y, z); GX_Color4u8(c.r, c.g, c.b, c.a); }

static void raute(f32 x, f32 y, f32 z, f32 r, GXColor c) {
	punkt(x - r, y, z, c); punkt(x, y - r, z, c); punkt(x + r, y, z, c); punkt(x, y + r, z, c);
}

static void ebene2d(void) {
	Mtx m;
	guMtxIdentity(m);
	GX_LoadPosMtxImm(m, GX_PNMTX0);
	GX_LoadProjectionMtx(proj2, GX_ORTHOGRAPHIC);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	mischen(false);
}

// ---------------------------------------------------------------- 2D: Text, Flaechen, Ringe
static const Zeichen *finde(const Zeichen *s, int n, u32 c) {
	for (int i = 0; i < n; i++) if (s[i].c == c) return s + i;
	return s;
}

static u32 naechstes(const char **t) {
	u32 c = (u8)*(*t)++;
	if ((c & 0xE0) == 0xC0 && **t) c = (c & 31) << 6 | ((u8)*(*t)++ & 63);
	return c;
}

static f32 textbreite(const char *t, f32 px, bool gr) {
	f32 b = 0;
	while (*t) b += finde(gr ? gross : klein, gr ? N_gross : N_klein, naechstes(&t))->w;
	return b * px / (gr ? PX_gross : PX_klein);
}

// lage: 0 links, 0.5 mittig, 1 rechts
static void text(f32 x, f32 y, f32 px, f32 lage, F3 f, f32 alpha, const char *t) {
	bool gr = px > 48;
	f32 s = px / (gr ? PX_gross : PX_klein);
	GXColor c = F(f, alpha);
	x -= textbreite(t, px, gr) * lage;
	art(TEXT);
	while (*t) {
		const Zeichen *z = finde(gr ? gross : klein, gr ? N_gross : N_klein, naechstes(&t));
		f32 a = x + z->ox * s, o = y + z->oy * s, b = z->b * s, h = z->h * s;
		f32 u0 = z->x / 512.0f, v0 = z->y / 512.0f, u1 = (z->x + z->b) / 512.0f, v1 = (z->y + z->h) / 512.0f;
		if (z->b) {
			GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
			punkt(a, o, 0, c); GX_TexCoord2f32(u0, v0);
			punkt(a + b, o, 0, c); GX_TexCoord2f32(u1, v0);
			punkt(a + b, o + h, 0, c); GX_TexCoord2f32(u1, v1);
			punkt(a, o + h, 0, c); GX_TexCoord2f32(u0, v1);
			GX_End();
		}
		x += z->w * s;
	}
}

static void flaeche(f32 x, f32 y, f32 b, f32 h, f32 r, GXColor oben, GXColor unten) {
	art(FLACH);
	GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, 38);
	GXColor mi = {(oben.r + unten.r) / 2, (oben.g + unten.g) / 2, (oben.b + unten.b) / 2, (oben.a + unten.a) / 2};
	punkt(x + b / 2, y + h / 2, 0, mi);
	for (int i = 0; i <= 36; i++) {
		int k = i % 36, e = k / 9;
		f32 w = (k % 9) / 8.0f * M_PI / 2 + e * M_PI / 2;
		f32 mx = (e == 0 || e == 3) ? x + b - r : x + r, my = e < 2 ? y + h - r : y + r;
		punkt(mx + cosf(w) * r, my + sinf(w) * r, 0, e < 2 ? unten : oben);
	}
	GX_End();
}

static void bogen(f32 x, f32 y, f32 r, f32 dick, f32 anteil, GXColor c0, GXColor c1) {
	int n = 40;
	art(FLACH);
	GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (n + 1) * 2);
	for (int i = 0; i <= n; i++) {
		f32 t = i / (f32)n, w = -M_PI / 2 + t * anteil * 2 * M_PI;
		GXColor c = {c0.r + (c1.r - c0.r) * t, c0.g + (c1.g - c0.g) * t, c0.b + (c1.b - c0.b) * t, c0.a + (c1.a - c0.a) * t};
		punkt(x + cosf(w) * (r - dick), y + sinf(w) * (r - dick), 0, c);
		punkt(x + cosf(w) * r, y + sinf(w) * r, 0, c);
	}
	GX_End();
}

static void schein(f32 x, f32 y, f32 rx, f32 ry, F3 f, f32 a) {
	art(FLACH);
	mischen(true);
	GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, 34);
	punkt(x, y, 0, F(f, a));
	for (int i = 0; i <= 32; i++) punkt(x + cosf(i * M_PI / 16) * rx, y + sinf(i * M_PI / 16) * ry, 0, F(f, 0));
	GX_End();
	mischen(false);
}

static void anzeige(f32 x, f32 y, f32 wert, bool da, F3 a, F3 b, const char *zahl, const char *name) {
	bogen(x, y, 33, 7, 1, F(GRAU, 0.18f), F(GRAU, 0.18f));
	if (da) bogen(x, y, 33, 7, wert < 0.01f ? 0.01f : wert > 1 ? 1 : wert, F(a, 1), F(b, 1));
	text(x, y - 13, 22, 0.5f, WEISS, da ? 1 : 0.4f, da ? zahl : "--");
	text(x, y + 38, 19, 0.5f, GRAU, 1, name);
}

// ---------------------------------------------------------------- 3D: weiche Formen mit Licht
#define NL 16
#define NM 28
typedef struct { V3 p[NL + 1][NM + 1], n[NL + 1][NM + 1]; } Netz;
static Netz schirm, glas, fuss, hals, bogenring, stab, kugel, kappe, kachel, karte, globus, breitenkreis, laengenkreis;

static f32 hoch(f32 v, f32 e) { return (v < 0 ? -1 : 1) * powf(fabsf(v), e); }

// Superquadrik: e klein = Kasten mit runden Kanten, e = 1 Kugel
static void form(Netz *n, f32 e1, f32 e2, f32 sx, f32 sy, f32 sz) {
	for (int i = 0; i <= NL; i++) for (int j = 0; j <= NM; j++) {
		f32 a = (i / (f32)NL - 0.5f) * M_PI, b = (j / (f32)NM * 2 - 1) * M_PI;
		f32 ca = i % NL ? cosf(a) : 0, sa = sinf(a), cb = cosf(b), sb = sinf(b);
		n->p[i][j] = (V3){sx * hoch(ca, e1) * hoch(cb, e2), sy * hoch(ca, e1) * hoch(sb, e2), sz * hoch(sa, e1)};
		V3 m = {hoch(ca, 2 - e1) * hoch(cb, 2 - e2) / sx, hoch(ca, 2 - e1) * hoch(sb, 2 - e2) / sy, hoch(sa, 2 - e1) / sz};
		f32 l = sqrtf(m.x * m.x + m.y * m.y + m.z * m.z) + 1e-6f;
		n->n[i][j] = (V3){m.x / l, m.y / l, m.z / l};
	}
}

static void ring(Netz *n, f32 R, f32 r, f32 von, f32 bis) {
	for (int i = 0; i <= NL; i++) for (int j = 0; j <= NM; j++) {
		f32 a = i / (f32)NL * 2 * M_PI, b = von + (bis - von) * j / NM;
		V3 m = {cosf(a) * cosf(b), cosf(a) * sinf(b), sinf(a)};
		n->n[i][j] = m;
		n->p[i][j] = (V3){R * cosf(b) + r * m.x, R * sinf(b) + r * m.y, r * m.z};
	}
}

static void zeichne(Netz *n, Mtx welt, f32 x, f32 y, f32 z, F3 f, f32 leucht) {
	Mtx t, m, nm;
	lage3d(t, 1, 0, x, y, z);
	mal(welt, t, m);
	f32 l = sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
	for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) nm[i][j] = j < 3 ? m[i][j] / l : 0;
	GX_LoadPosMtxImm(m, GX_PNMTX0);
	GX_LoadNrmMtxImm(nm, GX_PNMTX0);
	GX_SetChanMatColor(GX_COLOR0A0, F(f, 1));
	u8 u = 46 + leucht * 190;
	GX_SetChanAmbColor(GX_COLOR0A0, (GXColor){u, u, u + 12, 255});
	for (int a = 0; a < NL; a++) {
		GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (NM + 1) * 2);
		for (int b = 0; b <= NM; b++) for (int k = 0; k < 2; k++) {
			V3 *p = &n->p[a + k][b], *q = &n->n[a + k][b];
			GX_Position3f32(p->x, p->y, p->z);
			GX_Normal3f32(q->x, q->y, q->z);
		}
		GX_End();
	}
}

static void formen_bauen(void) {
	form(&schirm, 0.25f, 0.25f, 0.95f, 0.62f, 0.11f);
	form(&glas, 0.2f, 0.2f, 0.82f, 0.49f, 0.03f);
	form(&hals, 0.4f, 0.8f, 0.12f, 0.25f, 0.08f);
	form(&fuss, 0.4f, 0.9f, 0.48f, 0.06f, 0.26f);
	ring(&bogenring, 0.66f, 0.13f, M_PI / 2 + 0.62f, M_PI * 2.5f - 0.62f);
	form(&stab, 0.9f, 0.5f, 0.12f, 0.42f, 0.12f);
	form(&karte, 0.2f, 0.12f, 1.2f, 0.5f, 0.1f);
	form(&kachel, 0.3f, 0.3f, 0.38f, 0.27f, 0.09f);
	form(&kappe, 1, 1, 0.13f, 0.13f, 0.13f);
	form(&kugel, 1, 1, 0.42f, 0.42f, 0.42f);
	form(&globus, 1, 1, 0.66f, 0.66f, 0.66f);
	ring(&breitenkreis, 0.68f, 0.035f, 0, 2 * M_PI);
	laengenkreis = breitenkreis;
	for (int i = 0; i <= NL; i++) for (int j = 0; j <= NM; j++) {      // Ringe umlegen: Aequator und Laengenkreis
		V3 p = breitenkreis.p[i][j], n = breitenkreis.n[i][j];
		breitenkreis.p[i][j] = (V3){p.x, p.z, -p.y}; breitenkreis.n[i][j] = (V3){n.x, n.z, -n.y};
		laengenkreis.p[i][j] = (V3){-p.z, p.y, p.x}; laengenkreis.n[i][j] = (V3){-n.z, n.y, n.x};
	}
}

static void licht(int nr, f32 x, f32 y, f32 z, GXColor c) {
	GXLightObj l;
	guVector p = {x * 100, y * 100, z * 100};
	GX_InitLightPos(&l, p.x, p.y, p.z);
	GX_InitLightColor(&l, c);
	GX_InitLightAttn(&l, 1, 0, 0, 1, 0, 0);
	GX_LoadLightObj(&l, nr);
}

// ---------------------------------------------------------------- Menue
#define EIGENE 4
static const struct { const char *name[2], *info[2]; F3 farbe; } menue[EIGENE] = {
	{{"Wii-Menü", "Wii Menu"}, {"Zu den normalen Wii-Kanälen", "To the normal Wii channels"}, {150, 150, 255}},
	{{"Homebrew Channel", "Homebrew Channel"}, {"Zurück zu den Programmen", "Back to the programs"}, {104, 232, 164}},
	{{"Sprache / Language", "Language / Sprache"}, {NULL, NULL}, {255, 200, 92}},
	{{"Alles aus", "All off"}, {"Pi und Wii sauber ausschalten", "Safely switch off the Pi and the Wii"}, {255, 104, 116}},
};
enum { UMSCHALTEN = -1, WIIMENUE, HBC, SPRACHE, AUS };

static void symbol(int nr, Mtx m, f32 zeit, f32 an) {
	F3 f = misch((F3){84, 98, 130}, nr < 0 ? seitenfarbe[3] : menue[nr].farbe, 0.35f + 0.65f * an), dunkel = {52, 62, 88};
	art(LICHT);
	if (nr == UMSCHALTEN) {
		zeichne(&schirm, m, 0, 0.2f, 0, (F3){206, 216, 236}, 0);
		zeichne(&glas, m, 0, 0.2f, 0.1f, f, 0.45f + 0.15f * sinf(zeit * 2));
		zeichne(&hals, m, 0, -0.55f, -0.02f, dunkel, 0.1f);
		zeichne(&fuss, m, 0, -0.78f, 0, (F3){206, 216, 236}, 0);
	} else if (nr == AUS) {
		zeichne(&bogenring, m, 0, 0, 0, f, 0.15f);
		for (int i = -1; i <= 1; i += 2) zeichne(&kappe, m, i * 0.66f * sinf(0.62f), 0.66f * cosf(0.62f), 0, f, 0.15f);
		zeichne(&stab, m, 0, 0.55f, 0, f, 0.15f);
	} else if (nr == SPRACHE) {               // kleine Weltkugel
		F3 hell = misch(f, WEISS, 0.55f);
		zeichne(&globus, m, 0, 0, 0, f, 0.1f);
		zeichne(&breitenkreis, m, 0, 0, 0, hell, 0.3f);
		zeichne(&laengenkreis, m, 0, 0, 0, hell, 0.3f);
	} else if (nr == WIIMENUE) {
		for (int i = 0; i < 4; i++) zeichne(&kachel, m, (i % 2 ? 0.44f : -0.44f), (i / 2 ? 0.33f : -0.33f) + 0.03f * sinf(zeit * 2 + i), 0.05f * sinf(zeit * 1.4f + i * 1.6f), misch(f, WEISS, i * 0.17f), 0.1f);
	} else {
		static const V3 o[3] = {{-0.42f, -0.28f, 0}, {0.46f, -0.12f, 0.1f}, {-0.02f, 0.5f, -0.1f}};
		for (int i = 0; i < 3; i++) zeichne(&kugel, m, o[i].x, o[i].y + 0.07f * sinf(zeit * 1.7f + i * 2), o[i].z, misch(f, WEISS, i * 0.14f), 0.1f);
	}
}

static void wellen(f32 zeit, f32 alpha) {
	art(FLACH);
	GX_LoadPosMtxImm(sicht, GX_PNMTX0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
	mischen(true);
	const int nx = 54, nz = 34 * (0.4f + menge / 15);
	for (int j = 0; j < nz; j++) {
		f32 z = 2.5f - j * 0.55f, tiefe = j / (f32)nz;
		GX_Begin(GX_QUADS, GX_VTXFMT0, nx * 4);
		for (int i = 0; i < nx; i++) {
			f32 x = (i - nx / 2 + 0.5f) * 0.48f;
			f32 h = sinf(x * 0.62f + zeit * 0.9f) * 0.24f + sinf(z * 0.75f + zeit * 1.25f) * 0.26f;
			raute(x, -1.75f + h, z, 0.03f + 0.02f * tiefe, F(misch(obenf, untenf, fminf(1, fmaxf(0, 0.5f + h))), alpha * (1 - tiefe) * 0.85f * (0.55f + h)));
		}
		GX_End();
	}
}

// Seidenband: durchscheinende Flaechen, die an steilen Stellen heller leuchten
#define BX 72
#define BZ 18
static void band(f32 zeit, f32 alpha) {
	static f32 y[BZ + 1][BX + 1];
	static GXColor c[BZ + 1][BX + 1];
	const f32 dx = 15.0f / BX, dz = 4.6f / BZ;
	art(FLACH);
	GX_LoadPosMtxImm(sicht, GX_PNMTX0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
	mischen(true);
	for (int s = 0; s < 5; s++) {
		f32 da = alpha * anteil(s, menge / 3);
		if (da < 0.01f) continue;
		f32 t = zeit * (0.55f + 0.13f * s) + s * 2.1f;
		F3 f1 = s & 1 ? obenf : untenf, f2 = s & 1 ? untenf : obenf;
		for (int i = 0; i <= BX; i++) {
			f32 x = i * dx - 7.5f, a = sinf(x * 0.52f + t) * 0.42f, b = x * 0.95f - t * 0.8f, d = x * 0.33f + t * 0.9f;
			for (int j = 0; j <= BZ; j++) {
				f32 z = j * dz;
				y[j][i] = -0.95f + s * 0.12f + a + sinf(b + z * 0.75f) * 0.2f + sinf(d + z * 1.25f) * 0.24f;
			}
		}
		for (int j = 0; j <= BZ; j++) for (int i = 0; i <= BX; i++) {
			f32 sx = (y[j][i < BX ? i + 1 : i] - y[j][i > 0 ? i - 1 : i]) / (2 * dx);
			f32 sz = (y[j < BZ ? j + 1 : j][i] - y[j > 0 ? j - 1 : j][i]) / (2 * dz);
			f32 v = fabsf(0.16f - sz) / sqrtf(1 + sx * sx + sz * sz), k = 1 - fminf(1, v * 1.7f), u = j / (f32)BZ;
			c[j][i] = F(misch(misch(f1, f2, i / (f32)BX), WEISS, k * k * k * 0.45f), da * (0.05f + 0.34f * k * k * k) * sinf(u * M_PI));
		}
		for (int j = 0; j < BZ; j++) {
			GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (BX + 1) * 2);
			for (int i = 0; i <= BX; i++) for (int k = 0; k < 2; k++) punkt(i * dx - 7.5f, y[j + k][i], (j + k) * dz - 4, c[j + k][i]);
			GX_End();
		}
	}
}

static V3 sterne[220];                       // Zufallszahlen 0 bis 1

// Lavalampe: Wachs steigt langsam auf, verschmilzt und trennt sich wieder.
// Ab und zu loest sich aus verschmolzenem Wachs ein Tropfen und sinkt zurueck auf den Boden,
// manchmal an einem langen Strang. Reisst der, bleibt eine kleine Kugel uebrig.
#define LX 92
#define LY 58
#define TROPFEN 4
#define STRANG 7
static struct { f32 x, y, v, r, alter, strang, ax, ay; int von; } tropfen[TROPFEN];   // r = 0: frei
static f32 faden = 1;                        // Laenge der Faeden, je nach Mischung
static f32 fehlt[MAXZAHL];                   // Masse, die ein Tropfen seiner Kugel genommen hat
static void tropfen_weiter(f32 dt, f32 *bx, f32 *by, f32 *br, int n) {
	static f32 warte = 5;
	for (int i = 0; i < n; i++) {
		fehlt[i] *= 1 - fminf(1, dt * 0.05f);        // waechst langsam nach
		br[i] = fmaxf(0, br[i] - fehlt[i]);
	}
	if ((warte -= dt) < 0 && fokus < 0.05f) {
		warte = 1;                                   // nichts Passendes: gleich noch einmal schauen
		int frei = -1, wahl_i = -1, start = rand() % n;
		for (int t = 0; t < TROPFEN; t++) if (tropfen[t].r <= 0) frei = t;
		for (int q = 0; q < n && frei >= 0 && wahl_i < 0; q++) {
			int i = (start + q) % n;
			if (by[i] < 70 || by[i] > 320 || br[i] < 1300) continue;
			for (int j = 0; j < n; j++) {            // beruehrt eine zweite Kugel, die hoeher liegt
				f32 ex = bx[i] - bx[j], ey = by[i] - by[j], w = sqrtf(br[i]) + sqrtf(br[j]);
				if (j != i && ey > 0 && br[j] > 900 && ex * ex + ey * ey < w * w * 0.9f) { wahl_i = i; break; }
			}
		}
		if (wahl_i >= 0) {
			f32 g = 17 + rand() % 9;
			tropfen[frei].x = bx[wahl_i] + (rand() % 21 - 10); tropfen[frei].y = by[wahl_i] + 8;
			tropfen[frei].v = -8; tropfen[frei].r = g; tropfen[frei].alter = 0; tropfen[frei].von = wahl_i;
			tropfen[frei].strang = rand() % 5 < 3 ? (95 + rand() % 60) * faden : 0;   // Laenge, bei der er reisst
			warte = 6 + rand() % 9;
		}
	}
	for (int t = 0; t < TROPFEN; t++) if (tropfen[t].r > 0) {
		tropfen[t].alter += dt;
		if (tropfen[t].strang > 0) {                 // haengt noch an seiner Kugel
			int i = tropfen[t].von;
			if (i < n) { tropfen[t].ax = bx[i]; tropfen[t].ay = by[i] + 0.5f * sqrtf(br[i]); }
			if (i >= n || tropfen[t].ay > tropfen[t].y + 60) tropfen[t].strang = 0;
			else if (tropfen[t].y - tropfen[t].ay > tropfen[t].strang) {
				tropfen[t].strang = 0;
				for (int q = 0; q < TROPFEN; q++) if (tropfen[q].r <= 0) {   // die kleine Kugel aus der Mitte des Strangs
					tropfen[q].x = (tropfen[t].x + tropfen[t].ax) / 2; tropfen[q].y = (tropfen[t].y + tropfen[t].ay) / 2;
					tropfen[q].v = 4; tropfen[q].r = 10; tropfen[q].alter = 3; tropfen[q].strang = 0; tropfen[q].von = 0;
					break;
				}
			}
		}
		tropfen[t].v += ((tropfen[t].strang > 0 ? 15 : tropfen[t].r < 12 ? 20 : 27) - tropfen[t].v) * fminf(1, dt * 0.32f);   // wird schwer, sinkt dann gleichmaessig
		tropfen[t].y += tropfen[t].v * dt;
		tropfen[t].x += sinf(tropfen[t].alter * 0.6f + t * 2) * 3 * dt;
		if (tropfen[t].alter < 3 && tropfen[t].von < n) fehlt[tropfen[t].von] += tropfen[t].r * tropfen[t].r * dt / 3;
		if (tropfen[t].y > 545) tropfen[t].r = 0;    // im Wachs am Boden aufgegangen
	}
}
// Jede Kugel hat eine Temperatur: unten heizt sie, steigt, kuehlt oben ab und sinkt wieder.
// Die Waerme sitzt unter der Mitte, dort steigt am meisten auf, aussen am wenigsten.
// Oben haengen hoechstens zwei, der groesste Teil bleibt am Boden (Wachs mit gut eingestellter Dichte).
enum { UNTEN, STEIGT, OBEN, SINKT };
#define SAEULE 6
static struct { f32 x, y, v, t, ziel, x0, heiz, flach, fv, saeule; int was; } wachs[MAXZAHL];
// dichte: -1 = kein Perchlorethylen, leichtes Wachs; 0 = 5 Tropfen, gut eingestellt; +1 = 10 Tropfen, schweres Wachs.
// Jeder Tropfen aendert auch Groessenverteilung, Zaehigkeit und Fadenlaenge. Die Wachsmenge bleibt immer gleich.
static f32 dichte, klarheit = 0.5f, kgross[MAXZAHL], zaeh = 1;
static bool stoss;                           // gerade ein Tropfen dazu oder weg: alles kommt kurz in Bewegung
static void mischung(int t, f32 dt) {
	static bool da;
	f32 w = da ? fminf(1, dt * 0.15f) : 1, soll = 0, ist = 0;
	da = true;
	for (int i = 0; i < MAXZAHL; i++) {
		f32 a = 34 + i * 37 % 34, b = 34 + (i * 37 + abs(t) * 11) % 34;
		kgross[i] += (b - kgross[i]) * w; soll += a * a; ist += kgross[i] * kgross[i];
	}
	for (int i = 0; i < MAXZAHL; i++) kgross[i] *= sqrtf(soll / ist);
	zaeh += (1 + 0.35f * sinf(t * 2.1f) - zaeh) * w; faden += (1 + 0.35f * sinf(t * 1.3f) - faden) * w;
}
static f32 zufall(void) { return (rand() & 1023) / 1023.0f; }
static f32 wachs_r(int i) { return kgross[i]; }
static void wachs_weiter(f32 zeit, f32 dt, int n) {
	static f32 warm;
	static bool da;
	if (!da || dt > 20) {                        // Lampe war aus: kaltes Wachs liegt am Boden
		da = true; warm = 0; dt = 0;
		for (int i = 0; i < MAXZAHL; i++) {
			wachs[i].x = 40 + fmodf(i * 0.381f, 1) * 560; wachs[i].x0 = 40 + (zufall() + zufall()) * 280; wachs[i].y = 512; wachs[i].v = 0;
			wachs[i].t = zufall() * 0.35f; wachs[i].heiz = 0.8f + zufall() * 0.5f; wachs[i].flach = wachs[i].fv = wachs[i].saeule = 0; wachs[i].was = UNTEN;
		}
		for (int t = 0; t < TROPFEN; t++) tropfen[t].r = 0;
		memset(fehlt, 0, sizeof fehlt);
	}
	dt = fminf(0.2f, fmaxf(0, dt));
	warm = fminf(1, warm + dt / 45);
	mischung(lo.tropf - 6, dt);
	f32 schwer = fmaxf(0, dichte), leicht = fmaxf(0, -dichte);
	int luft = 0, oben = 0;
	if (stoss) {
		stoss = false;
		for (int i = 0; i < MAXZAHL; i++) { wachs[i].fv += (zufall() - 0.5f) * 0.6f; wachs[i].v += (zufall() - 0.5f) * 12; wachs[i].heiz = 0.8f + zufall() * 0.5f; }
	}
	for (int i = 0; i < n; i++) { luft += wachs[i].was != UNTEN; oben += (wachs[i].was == STEIGT || wachs[i].was == OBEN) && wachs[i].ziel < 130; }
	for (int i = 0; i < MAXZAHL; i++) {
		__typeof__(wachs[0]) *w = &wachs[i];
		f32 r = wachs_r(i);
		if (w->was == UNTEN) {
			w->t = fminf(1, w->t + dt * 0.034f * (1 - 0.4f * schwer + 0.6f * leicht) * w->heiz * (0.25f + 0.75f * warm));
			w->x += fmaxf(-3, fminf(3, (w->x0 - w->x) * 0.05f)) * dt;      // am Boden fliesst es nur traege
			w->v += ((512 - 30 * w->t - w->y) * 0.15f - w->v) * fminf(1, dt * 0.5f);
			if (w->t >= 1 && i < n && luft < fmaxf(1, n * (0.45f - 0.22f * schwer + 0.25f * leicht))) {
				w->was = STEIGT; luft++;
				w->saeule = (60 + zufall() * (warm < 1 ? 110 : 70)) * faden;
				w->ziel = 50 + r * 0.45f;
				if (oben >= 2 - 2 * schwer + 3 * leicht || zufall() < 0.25f + 0.6f * schwer - 0.2f * leicht) w->ziel = 150 + 80 * schwer + zufall() * 130;   // kehrt schon auf halbem Weg um
				else oben++;
			}
		} else if (w->was == STEIGT) {
			w->v += (-(13 + r * 0.17f) * (1 - 0.35f * schwer + 0.4f * leicht) / zaeh * fminf(1, (w->y - w->ziel) / 40 + 0.12f) - w->v) * fminf(1, dt * 0.5f);
			if (w->y < w->ziel + 8) w->was = OBEN;
		} else if (w->was == OBEN) {
			w->v += ((w->ziel - w->y) * 0.3f - w->v) * fminf(1, dt);
			w->t -= dt * (w->ziel < 130 ? 0.085f : 0.16f) * (1 + 0.6f * schwer - 0.55f * leicht);
			if (w->t < 0.3f) w->was = SINKT;
		} else {
			w->v += ((12 + r * 0.13f) * (1 + 0.5f * schwer - 0.3f * leicht) / zaeh - w->v) * fminf(1, dt * 0.35f);
			if (w->y > 498) { w->was = UNTEN; w->t = 0.1f + zufall() * 0.2f; w->x0 = 40 + (zufall() + zufall()) * 280; w->heiz = 0.8f + zufall() * 0.5f; }
		}
		w->y += w->v * dt;
		w->fv += (((w->was == OBEN && w->ziel < 130 ? 0.4f : w->was == STEIGT || w->was == SINKT ? -0.1f : 0) + (w->was == UNTEN ? 0 : 0.05f) * sinf(zeit * 0.3f + i) - w->flach) * 0.6f / zaeh - w->fv * zaeh) * dt;   // Oberflaechenspannung: Form federt sanft nach
		w->flach = fmaxf(-0.25f, fminf(0.6f, w->flach + w->fv * dt));
		if (w->was != UNTEN) {
			w->x += sinf(zeit * 0.21f + i * 2.4f) * 5 * dt;
			for (int j = 0; j < n; j++) if (j != i && wachs[j].was != UNTEN) {       // Wachs zieht Wachs an, aber nicht ganz ineinander
				f32 ex = wachs[j].x - w->x, ey = wachs[j].y - w->y, d = sqrtf(ex * ex + ey * ey), g = r + wachs_r(j);
				if (d < g * 1.05f) w->x += (d > g * 0.55f ? 4 : -5) * (ex > 0 ? 1 : -1) * dt;
			}
		}
		if (w->was != STEIGT || 478 - (w->y + r * 0.6f) > w->saeule) w->saeule = 0;    // Saeule zum Boden reisst
		w->x = fminf(600, fmaxf(40, w->x));
	}
}
// Schneller Kehrwert des Wii-Prozessors, auf 1/4000 genau, spart die langsame Division
static inline f32 kehrwert(f32 x) { f32 y; __asm__("fres %0,%1" : "=f"(y) : "f"(x)); return y; }
#define BAELLE (MAXZAHL * (1 + SAEULE) + TROPFEN * (1 + STRANG))
static void lava(f32 zeit, f32 alpha) {
	static f32 f[LY + 1][LX + 1];
	static f32 bx[BAELLE], by[BAELLE], br[BAELLE], kx[BAELLE], ky[BAELLE];
	static f32 vorher;
	int n = 0;
	F3 dunkel = misch((F3){0, 2, 50}, lavao, 0.3f);
	while (n < MAXZAHL && anteil(n, menge) > 0) n++;
	wachs_weiter(zeit, zeit - vorher, n);
	for (int i = 0; i < BAELLE; i++) { kx[i] = 1; ky[i] = 0.86f; }
	for (int i = 0; i < n; i++) {
		bx[i] = wachs[i].x; by[i] = wachs[i].y;
		br[i] = wachs_r(i);
		kx[i] = 1 / (1 + wachs[i].flach); ky[i] = 0.86f * (1 + wachs[i].flach);
		br[i] *= br[i] * anteil(i, menge);
		if (fokus > 0.01f) {
			f32 z = fokus * (0.55f + 0.4f * sterne[i].x), k = i * 2.4f + zeit * 0.5f, r = 30 + 90 * sterne[i].y;
			bx[i] += (fx + cosf(k) * r - bx[i]) * z;
			by[i] += (fy + sinf(k) * r - by[i]) * z;
		}
	}
	int kugeln = n;
	if (n) tropfen_weiter(fminf(0.2f, fmaxf(0, zeit - vorher)), bx, by, br, n);
	vorher = zeit;
	for (int t = 0; t < TROPFEN; t++) if (tropfen[t].r > 0) {
		f32 g = fminf(1, tropfen[t].alter / 3) * fminf(1, fmaxf(0, (545 - tropfen[t].y) / 60));
		bx[n] = tropfen[t].x; by[n] = tropfen[t].y; br[n++] = (tropfen[t].r * tropfen[t].r + 60) * g;
		f32 l = tropfen[t].y - tropfen[t].ay;
		if (tropfen[t].strang > 0 && l > 12) for (int q = 1; q <= STRANG; q++) {   // Strang: wird mit der Laenge duenner, in der Mitte am meisten
			f32 u = q / (STRANG + 1.0f), w = l / tropfen[t].strang;
			bx[n] = tropfen[t].ax + (tropfen[t].x - tropfen[t].ax) * u + sinf(u * M_PI) * sinf(zeit * 0.5f + t) * 7;
			by[n] = tropfen[t].ay + l * u;
			br[n] = (112 - 78 * w) * (1 - 0.25f * w * sinf(u * M_PI)) * g;
			if (tropfen[t].von < kugeln) br[tropfen[t].von] = fmaxf(0, br[tropfen[t].von] - 0.6f * br[n] * (1 - w));
			n++;
		}
	}
	for (int i = 0; i < MAXZAHL && anteil(i, menge) > 0; i++) {     // Saeulen: unten breit, reissen in der Mitte
		f32 l = 478 - (wachs[i].y + wachs_r(i) * 0.6f), w = l / (wachs[i].saeule + 0.01f), stark = (1 - fminf(1, fokus * 3)) * anteil(i, menge);
		if (wachs[i].saeule > 0 && l > 8 && stark > 0) for (int q = 1; q <= SAEULE; q++) {
			f32 u = q / (SAEULE + 1.0f);
			bx[n] = wachs[i].x; by[n] = 478 - l * u;
			br[n] = (330 - 265 * w) * (1 - 0.45f * w * sinf(u * M_PI)) * stark;
			if (i < kugeln) br[i] = fmaxf(0, br[i] - 0.5f * br[n] * (1 - w) * fminf(1, l / 40));
			n++;
		}
	}
	const f32 dx = BREIT / LX, dy = 480.0f / LY;
	static f32 boden[LX + 1];
	for (int i = 0; i <= LX; i++) boden[i] = 505 + sinf(i * dx * 0.012f + zeit * 0.07f) * 9;
	for (int j = 0; j <= LY; j++) {
		int m = 0;                                   // nur was in dieser Zeile sichtbar wirkt
		static f32 zx[BAELLE], zr[BAELLE], zk[BAELLE], ze[BAELLE];
		for (int k = 0; k < n; k++) {
			f32 ey = (j * dy - by[k]) * ky[k], e = ey * ey + 60;
			if (br[k] > e * 0.008f) { zx[m] = bx[k]; zr[m] = br[k]; zk[m] = kx[k]; ze[m++] = e; }
		}
		for (int i = 0; i <= LX; i++) {
		f32 x = i * dx, y = j * dy, u = boden[i] - y, v = 0;
		for (int k = 0; k < m; k++) {
			f32 ex = (x - zx[k]) * zk[k];
			v += zr[k] * kehrwert(ex * ex + ze[k]);
		}
		f[j][i] = v + 1300 / (u * u + 200);
		}
	}
	art(FLACH);
	mischen(false);
	static GXColor farbig[2][LX + 1];                // Farben jeder Zeile nur einmal berechnen
	for (int q = 0; q <= LY; q++) {
		for (int i = 0; i <= LX; i++) {
			f32 v = f[q][i], h = q / (f32)LY;
			if (v < 0.02f) { farbig[q & 1][i] = F(lavao, 0); continue; }
			f32 gx = f[q][i < LX ? i + 1 : i] - f[q][i ? i - 1 : i], gy = f[q < LY ? q + 1 : q][i] - f[q ? q - 1 : q][i];
			f32 g = sqrtf(gx * gx + gy * gy) + 0.0001f;
			f32 a = fminf(1, fmaxf(fmaxf(0, (v - 1) * 0.6f), 0.5f + (v - 1) / (g * 1.5f)));   // Rand immer gleich weich
			a = a * a * (3 - 2 * a);
			f32 l = (gx * 0.5f + gy * 0.85f) / (g + 0.12f) * 1.15f * fminf(1, fmaxf(0, (2.5f - v) / 1.5f));   // Licht von oben links, zur Mitte weich
			F3 c = misch(lavao, lavau, h);
			c = l > 0 ? misch(c, (F3){255, 214, 190}, l * 0.42f) : misch(c, dunkel, -l * 0.55f);
			f32 glut = fminf(1, v) * 0.16f, dicht = 0.72f;
			if (klarheit > 0.01f) {                  // Glas: innen durchsichtig, am Rand kraeftig, Glanzlicht oben links, Licht sammelt sich gegenueber
				f32 rand = 1 - fminf(1, fmaxf(0, (v - 1) / 1.5f)), nl = (gx * 0.5f + gy * 0.85f) / (g + 0.12f);
				F3 k = misch(lavao, lavau, fminf(1, h * 0.8f + 0.2f));
				k = nl > 0 ? misch(k, (F3){255, 255, 255}, fminf(1, nl * nl * nl * rand * 1.1f)) : misch(k, lavau, -nl * rand * 0.8f);
				c = misch(c, k, klarheit);
				k = misch(k, (F3){255, 255, 255}, 0.12f * (1 - rand));      // Licht scheint durch, innen nicht mehr braun
				dicht += (0.13f + 0.72f * rand * rand - dicht) * klarheit;
				glut *= fmaxf(0, 1 - 1.5f * klarheit);                      // klare Fluessigkeit: kein trueber Schein um das Wachs
			}
			farbig[q & 1][i] = F(c, (glut + (dicht - glut) * a) * alpha);
		}
		if (!q) continue;
		GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (LX + 1) * 2);
		for (int i = 0; i <= LX; i++) {
			punkt(i * dx, (q - 1) * dy, 0, farbig[~q & 1][i]);
			punkt(i * dx, q * dy, 0, farbig[q & 1][i]);
		}
		GX_End();
	}
}

// Seifenblasen: duenner bunter Rand, Glanzpunkt oben links
static void blasen(f32 zeit, f32 alpha) {
	for (int i = 0; i < MAXZAHL * 3; i++) {
		f32 a = anteil(i, menge * 3) * alpha;
		if (a < 0.01f) break;
		V3 s = sterne[i];
		f32 r = 9 + 34 * s.z * s.z, w = fmodf(s.y + zeit * (0.02f + 0.03f * s.x), 1);
		f32 x = BREIT * fmodf(s.x * 7, 1) + sinf(zeit * (0.4f + s.y * 0.5f) + i) * 26, y = 480 + r - w * (500 + 2 * r);
		if (fokus > 0.01f) {
			f32 z = fokus * (0.5f + 0.45f * s.y), k = i * 2.4f + zeit * 0.6f, q = 30 + 150 * s.x;
			x += (fx + cosf(k) * q - x) * z; y += (fy + sinf(k) * q - y) * z;
		}
		F3 c = misch(obenf, untenf, s.x), d = misch(untenf, WEISS, 0.35f);
		art(FLACH);
		mischen(true);
		GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, 34);
		punkt(x, y, 0, F(c, 0.03f * a));
		for (int j = 0; j <= 32; j++) punkt(x + cosf(j * M_PI / 16) * r, y + sinf(j * M_PI / 16) * r, 0, F(misch(c, d, 0.5f + 0.5f * sinf(j * M_PI / 16 + zeit + i)), 0.42f * a));
		GX_End();
		bogen(x, y, r, 1.6f, 1, F(misch(c, WEISS, 0.35f), 0.75f * a), F(misch(c, WEISS, 0.35f), 0.75f * a));
		schein(x - r * 0.38f, y - r * 0.42f, r * 0.34f, r * 0.24f, WEISS, 0.8f * a);
	}
	mischen(false);
}

// Sternenflug: Sterne kommen aus der Mitte, mit A aus der Richtung des Zeigers
static void flug(f32 zeit, f32 alpha) {
	int n = menge * 15;
	f32 mx = BREIT / 2 + (fx - BREIT / 2) * fokus, my = 240 + (fy - 240) * fokus;
	art(FLACH);
	mischen(true);
	GX_Begin(GX_QUADS, GX_VTXFMT0, n * 4);
	for (int i = 0; i < n; i++) {
		V3 s = sterne[i];
		f32 z = 1 - fmodf(s.z + zeit * 0.09f, 1), z0 = z + 0.02f, z1 = z + 0.05f, k = i * 2.4f, r = 26 + 90 * s.x;
		f32 cx = cosf(k), cy = sinf(k), a = alpha * fminf(1, (1 - z) * 2.2f), b = 0.5f + 1.3f * (1 - z) * (0.4f + s.y);
		F3 f = misch(misch(obenf, untenf, s.y), WEISS, 0.45f);
		GXColor vorn = F(f, a), hint = F(f, 0);
		f32 x0 = mx + cx * r / z0, y0 = my + cy * r / z0, x1 = mx + cx * r / z1, y1 = my + cy * r / z1;
		punkt(x0 - cy * b, y0 + cx * b, 0, vorn); punkt(x0 + cy * b, y0 - cx * b, 0, vorn);
		punkt(x1 + cy * b * 0.4f, y1 - cx * b * 0.4f, 0, hint); punkt(x1 - cy * b * 0.4f, y1 + cx * b * 0.4f, 0, hint);
	}
	GX_End();
	mischen(false);
}

// Polarlicht: wehende Vorhaenge
static void polar(f32 zeit, f32 alpha) {
	const int n = 120;
	art(FLACH);
	mischen(true);
	for (int s = 0; s < 5; s++) {
		f32 da = alpha * anteil(s, menge / 3);
		if (da < 0.01f) continue;
		for (int teil = 0; teil < 2; teil++) {
			GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (n + 1) * 2);
			for (int i = 0; i <= n; i++) {
				f32 x = i * BREIT / n, q = x * 0.0075f, t = zeit * (0.16f + 0.03f * s) + s * 1.9f;
				f32 u = 330 - s * 34 + sinf(q + t) * 44 + sinf(q * 2.3f - t * 1.4f) * 20;
				f32 h = 190 + 60 * sinf(q * 1.3f + t * 0.8f + s), v = 0.5f + 0.5f * sinf(q * 6 + sinf(q * 2 + t) * 3 + t * 2);
				f32 a = da * (0.10f + 0.34f * v * v) * (0.6f + 0.4f * sinf(q * 0.9f - t));
				if (teil) { punkt(x, u, 0, F(untenf, a)); punkt(x, u + 26, 0, F(untenf, 0)); }
				else { punkt(x, u - h, 0, F(obenf, 0)); punkt(x, u, 0, F(untenf, a)); }
			}
			GX_End();
		}
	}
	mischen(false);
}

// Programm als 3D-Karte mit seinem Bild
static void app_karte(App *p, Mtx m, f32 an, f32 zeit) {
	art(LICHT);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
	F3 f = misch((F3){70, 80, 112}, seitenfarbe[p->seite], 0.25f + 0.55f * an);
	zeichne(&karte, m, 0, 0, 0, f, 0.12f + 0.1f * an);
	if (!p->bild) {
		for (int i = -1; i < 2; i++) zeichne(&kappe, m, i * 0.42f, 0, 0.1f, misch(f, WEISS, 0.5f), 0.2f);
		return;
	}
	art(TEXT);
	GX_LoadPosMtxImm(m, GX_PNMTX0);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP1, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	GX_LoadTexObj(&p->tex, GX_TEXMAP1);
	mischen(false);
	u8 h = 120 + 135 * an;
	GXColor c = {h, h, h, 255};
	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	punkt(-1.08f, 0.405f, 0.106f, c); GX_TexCoord2f32(0, 0);
	punkt(1.08f, 0.405f, 0.106f, c); GX_TexCoord2f32(1, 0);
	punkt(1.08f, -0.405f, 0.106f, c); GX_TexCoord2f32(1, 1);
	punkt(-1.08f, -0.405f, 0.106f, c); GX_TexCoord2f32(0, 1);
	GX_End();
}

static void himmel(f32 zeit) {
	ebene2d();
	art(FLACH);
	GX_Begin(GX_QUADS, GX_VTXFMT0, 8);
	GXColor o = F(himmelr, 1), m = F(himmelm, 1), u = o;
	punkt(0, 0, 0, o); punkt(BREIT, 0, 0, o); punkt(BREIT, 290, 0, m); punkt(0, 290, 0, m);
	punkt(0, 290, 0, m); punkt(BREIT, 290, 0, m); punkt(BREIT, 480, 0, u); punkt(0, 480, 0, u);
	GX_End();
	schein(BREIT * (0.24f + 0.04f * sinf(zeit * 0.21f)), 210, 330, 210, obenf, 0.20f);
	schein(BREIT * (0.78f + 0.04f * cosf(zeit * 0.17f)), 250, 340, 200, untenf, 0.13f);
	art(FLACH);
	GX_Begin(GX_QUADS, GX_VTXFMT0, 220 * 4);
	for (int i = 0; i < 220; i++) {
		f32 x = fmodf(sterne[i].x * BREIT + zeit * (2 + sterne[i].z * 7), BREIT);
		raute(x, sterne[i].y * 300, 0, 0.7f + 0.8f * sterne[i].z, F(WEISS, (0.2f + 0.6f * sterne[i].z) * (0.7f + 0.3f * sinf(zeit * 2 + i))));
	}
	GX_End();
}

// Priiloader wertet dieses Kennwort aus und startet dann das normale Wii-Menue
enum { WORT_MENUE = 0x50756E65, WORT_PRIILOADER = 0x4461636F };
static void zum_wiimenue(u32 wort) {
	*(vu32 *)0x8132FFFB = wort;
	DCFlushRange((void *)0x8132FFE0, 64);
	SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
}

// Der Pi schickt "So 27.12.2026", englisch wird daraus "Sun 27 Dec 2026"
static const char *datum_text(const char *d) {
	static const char *tage[7][2] = {{"Mo", "Mon"}, {"Di", "Tue"}, {"Mi", "Wed"}, {"Do", "Thu"}, {"Fr", "Fri"}, {"Sa", "Sat"}, {"So", "Sun"}};
	static const char monate[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
	static char aus[32];
	int t, m, j;
	if (!englisch || strlen(d) < 4 || sscanf(d + 3, "%d.%d.%d", &t, &m, &j) != 3 || m < 1 || m > 12) return d;
	for (int i = 0; i < 7; i++) if (!strncmp(d, tage[i][0], 2)) {
		snprintf(aus, sizeof aus, "%s %d %.3s %d", tage[i][1], t, monate + (m - 1) * 3, j);
		return aus;
	}
	return d;
}

static void eingepasst(f32 x, f32 y, f32 px, f32 max, F3 f, f32 a, const char *t) {
	f32 b = textbreite(t, px, false);
	text(x, y, b > max ? px * max / b : px, 0.5f, f, a, t);
}

#define HILFE1 T("Kreuz: Farben, Tempo     Minus, Plus: Anzahl     1: Thema     2: Uhr", "D-pad: colours, speed     Minus, Plus: amount     1: theme     2: clock")
#define HILFE2 T("A halten: Fokus     A + Kreuz: Transparenz, Farbverlauf     HOME: Hilfe     B: zurück", "Hold A: focus     A + D-pad: transparency, colour blend     HOME: help     B: back")
#define HILFE3 T("A + Plus, Minus: Perc-Tropfen     A + 2: klares Wachs     A + Kreuz: Transparenz, Verlauf     A + 1: Last", "A + Plus, Minus: perc drops     A + 2: clear wax     A + D-pad: transparency, blend     A + 1: load")
static bool heim_raus, priiloader;
static volatile int knopf;           // Power-Knopf an Wii oder Wiimote
static void knopf_wii(void) { knopf = 1; }
static void knopf_mote(s32 k) { knopf = 1; }

int main(int argc, char **argv) {
#ifdef DEMO
	aus_wii = argc < 1 || !argv || !argv[0];
#else
	aus_wii = argc > 0 && argv && argv[0] && !strncmp(argv[0], "/title", 6);   // von Priiloader aus dem Speicher der Wii
#endif
	puffer_holen();
	VIDEO_Init();
	WPAD_Init();
	PAD_Init();
	bild_start();
	WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
	WPAD_SetVRes(WPAD_CHAN_ALL, (int)BREIT, 480);
	SYS_SetPowerCallback(knopf_wii);
	WPAD_SetPowerButtonCallback(knopf_mote);
	CONF_Init();
	bool wii_deutsch = CONF_GetLanguage() == CONF_LANG_GERMAN;
	formen_bauen();
	srand(7);
	for (int i = 0; i < 220; i++) sterne[i] = (V3){rand() / (f32)RAND_MAX, rand() / (f32)RAND_MAX, rand() / (f32)RAND_MAX};
	LWP_MutexInit(&schloss, false);
	lwp_t t = LWP_THREAD_NULL;
#ifdef DEMO
	strcpy(neu.uhr, "20:15:42"); strcpy(neu.datum, "So 27.12.2026");
	neu.temp = 41; neu.cpu = 23; neu.ram = 27; neu.wlan = -58; neu.frei = 98499; neu.gesamt = 107492; neu.an = 83; neu.nr = 1;
	strcpy(neu.ip, "192.0.2.10"); neu.netz = 1;
	verbunden = 1;
	LWP_CreateThread(&t, app_thread, NULL, NULL, 128 * 1024, 80);
#else
	LWP_CreateThread(&t, pi_thread, NULL, NULL, 128 * 1024, 80);
#endif
	// Zustand: 0 Menue, 1 Rueckfrage aus, 2 wartet auf den Pi, 3 Countdown, 4 Meldung, 5 Vorsicht, 6 laedt Programm
	int zustand = 0, seite = 1, stand[SEITEN] = {0}, hinten = -1, start_nr = -1;
	bool umgezogen = false;
	f32 rein = 0, lauf = 1, stark[THEMEN] = {0};
	f32 lz = 0, vorher = 0, tempo = 1, weg = 0, hinweis = 0, uhrda = 0, deck = 1, verlauf0 = 0, punktda = 0;   // lz: Zeit der Hintergruende, laeuft je nach Tempo
	char hin1[192] = "", hin2[192] = "";
	bool last_an = false;
	u64 ruhe = gettime(), eins = 0;
	f32 rx = 0, ry = 0;
	bool nun_frei = true, kombi = false;             // kombi: A mit Steuerkreuz, dann kein Fokus
	f32 lage = 0, blick = 0, neig = 0, w[4] = {0}, start = 0, auf = 0, zx = 0, zy = 0, zug = 0;
	char meldung[80] = "";
	u64 t0 = gettime(), seit = t0;
	bool stick_frei = true;
	while (1) {
		f32 zeit = ticks_to_millisecs(diff_ticks(t0, gettime())) / 1000.0f;
		englisch = lo.sprache ? lo.sprache == 2 : !wii_deutsch;
		// ---- Eingaben
		WPAD_ScanPads();
		PAD_ScanPads();
		u32 k = 0, halt = 0;
		ir_t ir = {0};
		for (int i = 0; i < 4; i++) {
			k |= WPAD_ButtonsDown(i);
			halt |= WPAD_ButtonsHeld(i);
			if (!ir.valid) WPAD_IR(i, &ir);
		}
		u32 g = PAD_ButtonsDown(0);
		s8 sx = PAD_StickX(0);
		bool links = k & WPAD_BUTTON_LEFT || g & PAD_BUTTON_LEFT || (stick_frei && sx < -45);
		bool rechts = k & WPAD_BUTTON_RIGHT || g & PAD_BUTTON_RIGHT || (stick_frei && sx > 45);
		int kreuz = rechts - links, rand = 0;        // Steuerkreuz laeuft am Ende einer Seite auf der naechsten weiter, Wischen nicht
		bool ok = k & WPAD_BUTTON_A || g & PAD_BUTTON_A, zurueck = k & WPAD_BUTTON_B || g & PAD_BUTTON_B;
		int blatt = (k & (WPAD_BUTTON_PLUS | WPAD_BUTTON_DOWN) || g & (PAD_TRIGGER_R | PAD_BUTTON_DOWN)) - (k & (WPAD_BUTTON_MINUS | WPAD_BUTTON_UP) || g & (PAD_TRIGGER_L | PAD_BUTTON_UP));
		bool heim = k & WPAD_BUTTON_HOME || g & PAD_BUTTON_START;
		stick_frei = abs(sx) < 25;
		// 1 kurz: Hintergrund wechseln, 1 lang: Lounge
		bool kurz = g & PAD_BUTTON_Y, lang = false;
		if (k & WPAD_BUTTON_1 && !(halt & WPAD_BUTTON_B)) eins = gettime();
		if (eins && halt & WPAD_BUTTON_B) { k |= WPAD_BUTTON_1; eins = 0; }     // 1 kurz vor B gedrueckt: auch das ist Priiloader
		if (eins && diff_msec(eins, gettime()) >= 1000) { lang = true; eins = 0; }
		else if (eins && !(halt & WPAD_BUTTON_1)) { kurz = true; eins = 0; }
#ifdef DEMO
		static int lprobe = -1, lbild;
		if (lprobe < 0 && napps) lprobe = access("usb:/loungetest", 0) == 0 ? 1 : access("usb:/schonertest", 0) == 0 ? 2 : access("usb:/lavatest", 0) == 0 ? 3 : access("usb:/wischtest", 0) == 0 ? 4 : access("usb:/farbtest", 0) == 0 ? 5 : 0;
		if (lprobe == 5) {                           // Lounge mit RGB-Verlauf
			lbild++;
			lang = lbild == 5;
			if (lbild == 20) k |= WPAD_BUTTON_LEFT;
		}
		if (lprobe == 4) {                           // 30 bis 60 nach links ziehen, 90 bis 110 Reiter, 130 antippen links
			lbild++;
			if (lbild == 30 || lbild == 90 || lbild == 130) { k |= WPAD_BUTTON_A; ok = true; }
			if ((lbild >= 30 && lbild < 60) || (lbild >= 90 && lbild < 110) || (lbild >= 130 && lbild < 133)) halt |= WPAD_BUTTON_A;
			ir.valid = 1;
			if (lbild < 75) { ir.x = 480 - fmaxf(0, fminf(30, lbild - 30)) * 10; ir.y = 230; }
			else if (lbild < 120) { ir.x = 250 + fmaxf(0, fminf(20, lbild - 90)) * 8; ir.y = 430; }
			else { ir.x = 120; ir.y = 210; }
		}
		if (lprobe == 3) {
			lbild++;
			if (lbild == 1) {
				if (access("usb:/schwer", 0) == 0) lo.tropf = 11;
				if (access("usb:/leicht", 0) == 0) lo.tropf = 1;
				if (access("usb:/klar", 0) == 0) lo.klar = 5;
			}
			lang = lbild == 20;
			last_an = lbild > 100;
			if (lbild == 300 || lbild == 310) { halt |= WPAD_BUTTON_A; k |= WPAD_BUTTON_2; }
			if (lbild == 780) { halt |= WPAD_BUTTON_A; k |= WPAD_BUTTON_PLUS; }
			if (lbild == 860) { k |= WPAD_BUTTON_HOME; heim = true; }
		}
		if (lprobe == 2) {
			lbild++;
			lang = lbild == 15;
			if (lbild == 40) { halt |= WPAD_BUTTON_A; k |= WPAD_BUTTON_LEFT; }
			if (lbild > 50 && lbild < 57) { halt |= WPAD_BUTTON_A; k |= WPAD_BUTTON_DOWN; }
			if (lbild == 75) { k |= WPAD_BUTTON_HOME; heim = true; }
			if (lbild == 95) { k |= WPAD_BUTTON_B; zurueck = true; }
			if (lbild == 130) ruhe -= secs_to_ticks(300);
			if (lbild == 200) { k |= WPAD_BUTTON_A; ok = true; }
		}
		if (lprobe == 1) {
			lbild++;
			lang = lbild == 20;
			kurz = lbild > 20 && lbild % 50 == 0;
			if (lbild % 50 == 25) k |= WPAD_BUTTON_RIGHT;
			if (lbild == 330) last_an = true;
			if (lbild > 330 && lbild < 336) k |= WPAD_BUTTON_PLUS;
			if (lbild > 230 && lbild < 300) { ir.valid = 1; ir.x = BREIT * 0.3f; ir.y = 150; }      // zeigen ohne A
			if (lbild > 370 && lbild < 440) { halt |= WPAD_BUTTON_A; ir.valid = 1; ir.x = BREIT * 0.7f; ir.y = 180; }
		}
#endif
		if (k || g || abs(sx) > 25 || (ir.valid && fabsf(ir.x - rx) + fabsf(ir.y - ry) > 12)) { ruhe = gettime(); rx = ir.x; ry = ir.y; }
		if (zustand) ruhe = gettime();
		if (lo_an && knopf) { lo_sichern |= lo_an == 3; lo_an = 0; }                   // Power-Knopf wirkt auch in der Lounge
		if (lo_an == 2) {                                // Bildschirmschoner: jede Taste weckt auf
			if (k || g) { lo_an = 0; k = g = 0; eins = 0; links = rechts = ok = zurueck = heim = kurz = lang = false; blatt = 0; }
		} else if (lo_an) {
			expansion_t ex;
			int nx = 0, ny = 0;
			for (int i = 0; i < 4; i++) {
				WPAD_Expansion(i, &ex);
				if (ex.type != WPAD_EXP_NUNCHUK || !(ex.nunchuk.js.mag > 0.3f)) continue;
				if (ex.nunchuk.js.mag > 0.7f) { nx = sinf(ex.nunchuk.js.ang * M_PI / 180) * 1.42f; ny = cosf(ex.nunchuk.js.ang * M_PI / 180) * 1.42f; }
				else nx = ny = 9;                        // halb gedrueckt: noch nicht wieder frei
			}
			if (!nx && !ny) nun_frei = true;
			else if (nx == 9 || !nun_frei) nx = ny = 0;
			else nun_frei = false;
			if (nx || ny) ruhe = gettime();
			Lounge alt = lo;
			int df = (k & WPAD_BUTTON_RIGHT || nx > 0) - (k & WPAD_BUTTON_LEFT || nx < 0), dt = (k & WPAD_BUTTON_UP || ny > 0) - (k & WPAD_BUTTON_DOWN || ny < 0);
			int dz = !!(k & WPAD_BUTTON_PLUS) - !!(k & WPAD_BUTTON_MINUS);
			hin2[0] = hinweis > 0 ? hin2[0] : 0;
			if (!(halt & WPAD_BUTTON_A)) kombi = false;
			else if (kurz) { last_an ^= 1; kurz = false; kombi = true; }      // A und 1: Last der Wii
			else if (lo.thema == LAVA && (dz || k & WPAD_BUTTON_2)) {      // A und +/-: Tropfen, A und 2: Klarheit
				static const char *klar[][2] = {{"milchig", "milky"}, {"leicht klar", "slightly clear"}, {"halb klar", "half clear"}, {"klar", "clear"}, {"glasklar", "crystal clear"}};
				kombi = true;
				if (dz) {
					int neu_t = lo.tropf + dz < 1 ? 1 : lo.tropf + dz > 11 ? 11 : lo.tropf + dz;
					stoss = neu_t != lo.tropf; lo.tropf = neu_t;
					snprintf(hin1, sizeof hin1, T("Wachs: %d Tropfen, %s", "Wax: %d drops, %s"), lo.tropf - 1, lo.tropf < 4 ? T("leicht", "light") : lo.tropf < 9 ? T("ausgewogen", "balanced") : T("schwer", "heavy"));
				} else { lo.klar = lo.klar % 5 + 1; snprintf(hin1, sizeof hin1, T("Wachs: %s", "Wax: %s"), klar[lo.klar - 1][englisch]); }
				dz = 0; k &= ~(WPAD_BUTTON_2 | WPAD_BUTTON_PLUS | WPAD_BUTTON_MINUS); hinweis = 2.5f; hin2[0] = 0;
			}
			else if (df || dt) {                         // A und hoch/runter: Transparenz, A und links/rechts: Farbverlauf
				kombi = true;
				if (dt) { lo.deck = lo.deck + dt < 1 ? 1 : lo.deck + dt > 10 ? 10 : lo.deck + dt; snprintf(hin1, sizeof hin1, T("Transparenz %d %%", "Transparency %d %%"), 100 - lo.deck * 10); }
				if (df) { lo.verlauf ^= 1; strcpy(hin1, lo.verlauf ? T("Farbverlauf an", "Colour blend on") : T("Farbverlauf aus", "Colour blend off")); }
				df = dt = 0; hinweis = 2.5f; hin2[0] = 0;
			}
			if (df) { lo.farbe = (lo.farbe + df + FARBEN) % FARBEN; snprintf(hin1, sizeof hin1, T("Farben: %s", "Colours: %s"), farben[lo.farbe].name[englisch]); }
			if (dt) { lo.tempo = lo.tempo + dt < 0 ? 0 : lo.tempo + dt >= TEMPI ? TEMPI - 1 : lo.tempo + dt; snprintf(hin1, sizeof hin1, T("Tempo %d von %d", "Speed %d of %d"), lo.tempo + 1, TEMPI); }
			if (dz) { lo.zahl = lo.zahl + dz < 1 ? 1 : lo.zahl + dz > MAXZAHL ? MAXZAHL : lo.zahl + dz; snprintf(hin1, sizeof hin1, T("Anzahl %d von %d", "Amount %d of %d"), lo.zahl, MAXZAHL); }
			if (kurz || k & WPAD_NUNCHUK_BUTTON_C) { lo.thema = (lo.thema + 1) % THEMEN; snprintf(hin1, sizeof hin1, T("Thema: %s", "Theme: %s"), themen[lo.thema][englisch]); }
			if (k & WPAD_BUTTON_2) { lo.uhr ^= 1; strcpy(hin1, lo.uhr ? T("Uhr an", "Clock on") : T("Uhr aus", "Clock off")); }
			if (lang) { lo.schoner ^= 1; strcpy(hin1, lo.schoner ? T("Bildschirmschoner an, nach 5 Minuten", "Screen saver on, after 5 minutes") : T("Bildschirmschoner aus", "Screen saver off")); }
			if (df || dt || dz || memcmp(&alt, &lo, sizeof lo)) { hinweis = 2.5f; hin2[0] = 0; }
			if (memcmp(&alt, &lo, sizeof lo)) lo_an = 3;     // etwas geaendert, beim Verlassen merken
			if (heim) { hinweis = 8; strcpy(hin1, HILFE1); strcpy(hin2, lo.thema == LAVA ? HILFE3 : HILFE2); }
			if (lo_an == 3 && (zurueck || hinweis <= 0)) { lo_sichern = 1; lo_an = 1; }      // merken, sobald der Text ausgeblendet ist
			if (zurueck) { lo_an = 0; hinweis = 0; }
			k = 0; links = rechts = ok = zurueck = heim = false; blatt = 0;
		} else if (zustand == 0 && lang) {
			lo_an = 1; hinweis = 8;
			strcpy(hin1, HILFE1);
			strcpy(hin2, lo.thema == LAVA ? HILFE3 : HILFE2);
			ok = links = rechts = heim = false; blatt = 0; k = 0;
		} else if (kurz) hinten = (hinten + 2) % 4 - 1;
		if (!lo_an && zustand == 0 && lo.schoner && diff_sec(ruhe, gettime()) >= 300) { lo_an = 2; hinweis = 0; }
		int liste[MAXAPPS], anzahl = EIGENE;
		if (seite) {
			anzahl = 0;
			for (int i = 0; i < napps; i++) if (apps[i].seite == seite) liste[anzahl++] = i;
		}
		// Wischen: A halten und ziehen dreht die Leiste, kurz antippen waehlt oder startet beim Loslassen
		static int griff, schritte;                  // griff: 0 nichts, 1 Leiste gedrueckt, 2 wird gezogen, 3 Reiter unten
		static f32 gx, gy;
		if (ir.valid) { zx = ir.x; zy = ir.y; }
		if (lo_an || zustand) griff = 0;
		else if (ir.valid && k & WPAD_BUTTON_A) {
			gx = zx; gy = zy; schritte = 0;
			griff = zy > 404 ? 3 : zy > 130 ? 1 : 0;
			if (griff == 1) ok = false;
		}
		zug = 0;
		bool getippt = false;
		if (griff && !(halt & WPAD_BUTTON_A)) {
			if (griff == 1) { ok = getippt = true; zx = gx; zy = gy; }
			griff = 0;
		}
		if (griff == 1 && fabsf(zx - gx) > 28 && anzahl > 1) { griff = 2; gx += zx > gx ? 28 : -28; }
		if (griff == 2) {
			f32 weit = (gx - zx) / 130;
			int n = (int)floorf(weit + 0.5f);
			if (n > schritte) { rechts = true; schritte++; }
			else if (n < schritte) { links = true; schritte--; }
			zug = fmaxf(-0.5f, fminf(0.5f, weit - schritte));
		}
		if (griff == 3 && ir.valid && zy > 380) {        // Reiter folgen dem Zeiger
			int n = (int)floorf((zx - (BREIT / 2 - SEITEN * 66)) / 132);
			if (n >= 0 && n < SEITEN && n != seite) blatt = n - seite;
			ok = false;
		}
		if (ir.valid || getippt) {
			if (ok && zustand == 0 && zy > 404) {
				int n = (int)((zx - (BREIT / 2 - SEITEN * 66)) / 132);
				if (zx > BREIT / 2 - SEITEN * 66 && n < SEITEN) { blatt = n - seite; ok = false; }
			} else if (ok && zustand == 0 && zy > 130 && anzahl > 1) {   // neben die Mitte gezeigt: erst dorthin drehen
				if (zx < BREIT * 0.33f) { links = true; ok = false; }
				else if (zx > BREIT * 0.67f) { rechts = true; ok = false; }
			}
		}
#ifdef DEMO                          // Vorfuehrung: blaettert von selbst und startet am Ende ein Programm
		static int bildnr;
		bildnr += napps > 0;
		if (bildnr == 90 || bildnr == 180 || bildnr == 270) blatt = 1;
		if (bildnr == 40) { stand[0] = 2; }
		if (bildnr == 330) blatt = -1;
		static int sprobe = -1;
		if (sprobe < 0 && napps) sprobe = access("usb:/sprachtest", 0) == 0;
		if (sprobe == 1) {                           // Sprachkachel dreimal druecken, dann Alles aus und Lounge-Hilfe
			blatt = bildnr == 20 ? -1 : 0;
			if (bildnr == 21) stand[0] = 2;
			ok = bildnr == 100 || bildnr == 160 || bildnr == 220;
			if (bildnr == 270) { lo_an = 1; hinweis = 8; strcpy(hin1, HILFE1); strcpy(hin2, HILFE3); }
		}
		static int probe = -1;
		if (probe < 0 && napps) probe = access("usb:/starttest", 0) == 0;
		if (probe == 1) {
			blatt = bildnr == 10;
			links = false;
			ok = bildnr == 60;
		}
		static int leer = -1;
		if (leer < 0 && napps) leer = access("usb:/leertest", 0) == 0;
		if (leer == 1) {                             // Teststick: 3-mal rechts bis Cockpit, 1-mal links zurueck; voller Stick: laeuft durch
			blatt = 0; kreuz = bildnr == 200 ? -1 : bildnr == 50 || bildnr == 90 || bildnr == 130;
			links = kreuz < 0; rechts = kreuz > 0;
		}
#endif
		if (zustand == 0 && !blatt && ((kreuz > 0 && rechts && stand[seite] >= anzahl - 1) || (kreuz < 0 && links && stand[seite] <= 0))) blatt = rand = kreuz;
		if (zustand == 0 && blatt) {
			seite = (seite + blatt + SEITEN) % SEITEN;
			rein = 0;
			ok = links = rechts = false;
			anzahl = EIGENE;
			if (seite) {
				anzahl = 0;
				for (int i = 0; i < napps; i++) if (apps[i].seite == seite) liste[anzahl++] = i;
			}
			if (rand) stand[seite] = rand > 0 || !anzahl ? 0 : anzahl - 1;
			lage = stand[seite];
		}
		if (neue_fassung && lo_an) lo_an = 0;
		if (beim_pc && apps_fertig && !umgezogen) {         // Spiele sind beim PC: gleich den Punkt "Stick an Wii" zeigen
			umgezogen = true;
			if (zustand == 0) {
				seite = 3; lage = stand[3] = 0; rein = 0; anzahl = 0;
				for (int i = 0; i < napps; i++) if (apps[i].seite == seite) liste[anzahl++] = i;
			}
		}
		if (stand[seite] >= anzahl) stand[seite] = 0;
		int wahl = stand[seite];
		App *app = seite && anzahl ? &apps[liste[wahl]] : NULL;
		if (neue_fassung && zustand == 0) {  // B halten verhindert die Uebernahme
			neue_fassung = 0;
			if (!(halt & WPAD_BUTTON_B)) { start_nr = MAXAPPS - 1; lade_ok = 0; lade_nr = start_nr; zustand = 6; ok = links = rechts = heim = false; k = 0; }
		}
		if (zustand == 0) {
			if (links && anzahl) wahl = (wahl + anzahl - 1) % anzahl;
			if (rechts && anzahl) wahl = (wahl + 1) % anzahl;
			if (knopf) { seite = 0; anzahl = EIGENE; app = NULL; wahl = AUS; ok = true; }
			if (heim) { heim_raus = true; break; }
			if (k & WPAD_BUTTON_1 && halt & WPAD_BUTTON_B) { priiloader = true; break; }   // B halten und 1
			if (k & WPAD_BUTTON_2 || g & PAD_BUTTON_X) { seite = 0; stand[0] = WIIMENUE; break; }   // Hotkey ins Wii-Menue
			stand[seite] = wahl;
			if (seite && anzahl) app = &apps[liste[wahl]];
			if (ok && seite) {
				if (app && !app->ordner[0]) {
					if (verbunden != 1) {
						strcpy(meldung, zeit < 300 ? T("Der Pi startet noch, bitte kurz warten", "The Pi is still starting, please wait") : T("Kein Pi gefunden", "No Pi found"));
						zustand = 4; seit = gettime();
					} else { antwort = 0; auftrag = beim_pc ? 'W' : 'P'; zustand = 2; }
				} else if (app) {
					start_nr = app - apps;
					if (app->warnung) zustand = 5;
					else { lade_ok = 0; lade_nr = start_nr; zustand = 6; }
				}
			} else if (ok) {
				if (wahl == HBC || wahl == WIIMENUE) break;
				if (wahl == SPRACHE) { lo.sprache = (lo.sprache + 1) % 3; lo_sichern = 1; }      // gilt sofort und wird auf dem Stick gemerkt
				else if (verbunden != 1) {
					strcpy(meldung, zeit < 300 ? T("Der Pi startet noch, bitte kurz warten", "The Pi is still starting, please wait") : T("Kein Pi gefunden", "No Pi found"));
					zustand = 4; seit = gettime();
				} else if (wahl == AUS && !knopf) zustand = 1;
				else { antwort = 0; auftrag = 'A'; zustand = 2; }
			}
			knopf = 0;
		} else if (zustand == 1) {
			if (ok || knopf) { antwort = 0; auftrag = 'A'; zustand = 2; knopf = 0; }
			else if (zurueck || heim || links || rechts) zustand = 0;
		} else if (zustand == 2) {
			if (antwort == 'O' && (auftrag != 'A' || pi_weg)) { zustand = 3; seit = gettime(); }
			else if (antwort == 'X') { strcpy(meldung, T("Der Pi antwortet nicht", "The Pi does not answer")); zustand = 4; seit = gettime(); auftrag = 0; }
			else if ((zurueck || heim) && antwort != 'O') { auftrag = 0; zustand = 0; }
		} else if (zustand == 5) {
			if (ok) { lade_ok = 0; lade_nr = start_nr; zustand = 6; }
			else if (zurueck || heim || links || rechts) zustand = 0;
		} else if (zustand == 6) {
			if (lade_ok > 0) break;
			if (lade_ok < 0) { strcpy(meldung, T("Das Programm lässt sich nicht laden", "This program cannot be loaded")); zustand = 4; seit = gettime(); }
		} else if (zustand == 3) {
			if (diff_sec(seit, gettime()) >= (auftrag == 'A' ? 15 : 4)) break;
		} else if (ok || zurueck || heim || diff_sec(seit, gettime()) > 4) zustand = 0;

		LWP_MutexLock(schloss);
		jetzt = neu;
		LWP_MutexUnlock(schloss);
		bool da = jetzt.nr != 0 || jetzt.uhr[0];

		// ---- Bewegung weich nachfuehren
		f32 d = wahl + zug - lage;
		bool rund = anzahl > 2;
		if (rund && d > anzahl / 2.0f) d -= anzahl;
		if (rund && d < -anzahl / 2.0f) d += anzahl;
		lage += d * (zug != 0 ? 0.3f : 0.13f);
		if (rund) lage = fmodf(lage + anzahl, anzahl);
		rein += (1 - rein) * 0.09f;
		lauf += (seite - lauf) * 0.16f;
		int grund = hinten >= 0 ? hinten : seite ? 2 : 0;    // 0 Seide, 1 Punkte, 2 Lavalampe
		if (lo_an) grund = lo.thema;
		for (int i = 0; i < THEMEN; i++) stark[i] += ((grund == i) - stark[i]) * 0.05f;
		f32 dt = fminf(0.1f, zeit - vorher);
		vorher = zeit;
		tempo += ((!lo_an ? 1 : lo.thema == LAVA ? lavatempi[lo.tempo] : tempi[lo.tempo]) - tempo) * 0.05f;
		lz += dt * tempo;
		menge += fminf(0.08f, fmaxf(-0.08f, (lo_an ? lo.zahl : 9) - menge));
		weg += (!!lo_an - weg) * 0.05f;
		hinweis = fmaxf(0, hinweis - dt);
		uhrda += ((lo_an && lo.uhr) - uhrda) * 0.05f;
		// Verlauf: alle 15 Sekunden zur naechsten Farbwelt, sehr weich
		bool wandert = lo_an && lo.verlauf;
		if (!wandert) verlauf0 = zeit;
		farben_nachziehen(!lo_an ? 0 : (lo.farbe + (int)((zeit - verlauf0) / 15)) % FARBEN, zeit, wandert ? 0.008f : 0.05f);
		deck += ((lo_an ? lo.deck / 10.0f : 1) - deck) * 0.05f;
		dichte += ((lo.tropf - 6) / 5.0f - dichte) * 0.012f;
		klarheit += ((lo.klar - 1) / 4.0f - klarheit) * 0.04f;
		bool zielt = lo_an && lo_an != 2 && !kombi && ir.valid && halt & (WPAD_BUTTON_A | WPAD_NUNCHUK_BUTTON_Z);
		if (zielt && fokus < 0.02f) { fx = ir.x; fy = ir.y; }
		if (zielt) { fx += (ir.x - fx) * 0.08f; fy += (ir.y - fy) * 0.08f; }
		fokus += (zielt - fokus) * 0.03f;
		blick += ((ir.valid ? (zx / BREIT - 0.5f) : 0.15f * sinf(zeit * 0.4f)) - blick) * 0.06f;
		neig += ((ir.valid ? (zy / 480 - 0.5f) : 0) - neig) * 0.06f;
		start += (1 - start) * 0.035f;
		auf += ((zustand ? 1 : 0) - auf) * 0.16f;
		f32 soll[4] = {jetzt.cpu / 100.0f, jetzt.ram / 100.0f, jetzt.gesamt > 0 ? jetzt.frei / (f32)jetzt.gesamt : 0, (jetzt.wlan + 90) / 45.0f};
		for (int i = 0; i < 4; i++) w[i] += ((da ? soll[i] : 0) - w[i]) * 0.08f;

		// ---- Hintergrund und 3D
		himmel(zeit);
		kamera(sicht, (V3){blick * 2.2f, 0.55f - neig * 0.8f, 6.6f - start * 0.6f}, (V3){0, -0.15f, 0});
		if (stark[LAVA] > 0.01f) lava(lz, stark[LAVA] * deck);
		if (stark[POLAR] > 0.01f) polar(lz, stark[POLAR] * deck);
		if (stark[STERNE] > 0.01f) flug(lz, stark[STERNE] * deck);
		if (stark[BLASEN] > 0.01f) blasen(lz, stark[BLASEN] * deck);
		GX_LoadProjectionMtx(proj3, GX_PERSPECTIVE);
		if (stark[SEIDE] > 0.01f) band(lz, stark[SEIDE] * deck);
		if (stark[PUNKTE] > 0.01f) wellen(lz, stark[PUNKTE] * deck);
		licht(GX_LIGHT0, -0.5f, 0.8f, 1, (GXColor){236, 240, 255, 255});
		licht(GX_LIGHT1, 0.9f, -0.3f, -0.4f, (GXColor){120, 90, 220, 255});
		GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
		GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
		f32 hier = start * (1 - weg);                    // Menues verschwinden in der Lounge
		for (int i = 0; i < anzahl && weg < 0.97f; i++) {
			f32 o = i - lage;
			if (rund && o > anzahl / 2.0f) o -= anzahl;
			if (rund && o < -anzahl / 2.0f) o += anzahl;
			if (fabsf(o) > 2.4f) continue;
			f32 nah = 1 - fminf(1, fabsf(o)), gr = (0.72f + 0.5f * nah) * hier * (0.3f + 0.7f * rein) * (1 - 0.12f * auf) * (seite ? 1 : 0.94f);
			Mtx m, b;
			lage3d(m, gr, -o * 0.6f + nah * sinf(zeit * 0.9f) * 0.42f + (1 - start) * 4 + (1 - rein) * 1.6f,
				o * 2.55f * (BREIT > 700 ? 1.12f : 0.92f) * (seite ? 1.1f : 1), 0.1f + 0.09f * nah * sinf(zeit * 1.5f), -1.5f * (1 - nah));
			mal(sicht, m, b);
			if (seite && apps[liste[i]].ordner[0]) app_karte(&apps[liste[i]], b, nah, zeit);
			else {
				GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
				GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
				symbol(seite ? UMSCHALTEN : i, b, zeit, nah);
			}
		}

		// ---- Anzeigen
		ebene2d();
		char s[40];
		f32 R = 44;
		if (jetzt.uhr[0]) {
			snprintf(s, sizeof s, "%.5s", jetzt.uhr);
			text(R - 4, 26, 74, 0, WEISS, fmaxf(hier, uhrda * 0.8f), s);
			text(R, 104, 22, 0, GRAU, fmaxf(hier, uhrda * 0.8f), datum_text(jetzt.datum));
		} else text(R, 44, 28, 0, GRAU, hier, verbunden != 2 ? T("Verbinde mit dem Pi ...", "Connecting to the Pi ...") : zeit < 300 ? T("Der Pi startet noch ...", "The Pi is still starting ...") : T("Kein Pi gefunden", "No Pi found"));
		const char *namen[4] = {"CPU", "RAM", T("GB frei", "GB free"), T("WLAN", "WiFi")};
		for (int i = 0; i < 4 && weg < 0.97f; i++) {
			f32 x = BREIT - R - 34 - (3 - i) * 82;
			if (i == 0) snprintf(s, sizeof s, "%d", jetzt.cpu);
			if (i == 1) snprintf(s, sizeof s, "%d", jetzt.ram);
			if (i == 2) snprintf(s, sizeof s, "%d", jetzt.frei / 1024);
			if (i == 3) snprintf(s, sizeof s, "%d", (int)(fminf(1, fmaxf(0, soll[3])) * 100));
			bool gut = da && (i != 2 || jetzt.gesamt > 0) && (i != 3 || jetzt.wlan > -200);
			F3 f1 = i < 2 ? (soll[i] > 0.85f ? ROT : CYAN) : i == 2 ? GRUEN : VIOLETT;
			anzeige(x, 68 - weg * 150, w[i], gut, f1, i < 2 ? VIOLETT : CYAN, s, namen[i]);
		}
		bool breit = BREIT > 800;                    // 16:9: zwischen Uhr und Kreisen, 4:3: unter den Kreisen
		f32 px = breit ? (R + 176 + BREIT - R - 34 - 3 * 82 - 32) / 2 : BREIT - R, py = breit ? 0 : 84, pl = breit ? 0.5f : 1;
		if (da && jetzt.temp > 0) {
			snprintf(s, sizeof s, "Pi %d °C", jetzt.temp);
			text(px, 48 + py, 24, pl, jetzt.temp > 70 ? ROT : WEISS, hier, s);
		}
		if (da && jetzt.netz == 0) text(px, 80 + py, 20, pl, ROT, hier, T("WLAN weg ...", "WiFi lost ..."));
		else if (da && jetzt.ip[0]) text(px, 80 + py, 20, pl, GRAU, hier, jetzt.ip);
		F3 mf = seite ? seitenfarbe[seite] : menue[wahl].farbe;
		f32 da2 = hier * (1 - auf);
		if (da2 > 0.02f) {
			static const char *sprachen[3][2] = {{"Automatisch wie die Wii, gerade Deutsch   A = ändern", "Automatic like the Wii, now English   A = change"},
				{"Immer Deutsch   A = ändern", ""}, {"", "Always English   A = change"}};
			const char *n = !seite ? menue[wahl].name[englisch] : app ? app_name(app) : apps_fertig ? beim_pc ? T("Die Spiele sind beim PC", "The games are on the PC") : T("Hier ist noch nichts", "Nothing here yet") : T("Einen Moment ...", "One moment ...");
			const char *z = !seite ? wahl == SPRACHE ? sprachen[lo.sprache][englisch] : menue[wahl].info[englisch] : app ? app_info(app) : apps_fertig ? beim_pc ? T("Zurückholen: Seite Tools, Stick an Wii", "Get them back: Tools page, Stick to Wii") : T("Programme gehören in den Ordner apps", "Programs belong in the apps folder") : verbunden == 2 ? T("Die Programme kommen, sobald der Pi da ist", "Programs appear once the Pi is ready") : T("Die Programme werden gelesen", "Reading the programs");
			schein(BREIT / 2, 356, 230, 42, mf, 0.2f * da2);
			eingepasst(BREIT / 2, 330, 34, BREIT - 120, WEISS, da2 * rein, n);
			eingepasst(BREIT / 2, 370, 20, BREIT - 120, (F3){196, 208, 230}, da2 * rein, z);
			// Leiste
			f32 lx = BREIT / 2 - SEITEN * 66;
			flaeche(lx - 6, 408, SEITEN * 132 + 12, 42, 20, F((F3){44, 50, 92}, 0.8f * da2), F((F3){20, 24, 52}, 0.8f * da2));
			schein(lx + lauf * 132 + 66, 429, 90, 30, mf, 0.35f * da2);
			flaeche(lx + lauf * 132, 413, 132, 32, 15.5f, F(misch(mf, WEISS, 0.15f), 0.85f * da2), F(misch(mf, (F3){20, 24, 60}, 0.3f), 0.85f * da2));
			for (int i = 0; i < SEITEN; i++) {
				f32 nah = 1 - fminf(1, fabsf(i - lauf));
				text(lx + i * 132 + 66, 416, 21, 0.5f, misch((F3){196, 208, 230}, (F3){12, 16, 40}, nah), da2, seitenname[i][englisch]);
			}
		}
		if (auf > 0.02f) {
			const char *z1 = "", *z2 = "";
			F3 f = mf;
			if (zustand == 1) { z1 = T("Wirklich ausschalten?", "Really switch off?"); z2 = T("A = ja     B = nein", "A = yes     B = no"); }
			if (zustand == 2 && antwort != 'K') { z1 = antwort == 'O' ? T("Der Pi fährt herunter", "The Pi is shutting down") : T("Der Pi wird gefragt", "Asking the Pi"); z2 = antwort == 'O' ? T("Bitte nichts ausschalten", "Please do not switch anything off") : T("B = abbrechen", "B = cancel"); }
			if (zustand == 2 && antwort == 'K') { z1 = T("Der PC kopiert noch", "The PC is still copying"); z2 = T("Es geht von selbst weiter     B = abbrechen", "It continues by itself     B = cancel"); f = GELB; }
			if (zustand == 3) {
				int rest = (auftrag == 'A' ? 15 : 4) - diff_sec(seit, gettime());
				if (auftrag == 'A') { snprintf(meldung, sizeof meldung, T("Aus in %d", "Off in %d"), rest); z1 = meldung; z2 = T("Bis zum nächsten Mal!", "See you next time!"); }
				else { z1 = T("Zurück ins Wii-Menü", "Back to the Wii Menu"); z2 = T("Dort etwa 15 Sekunden warten", "Wait there for about 15 seconds"); }
			}
			if (zustand == 5) { z1 = T("Vorsicht, das ändert die Wii!", "Careful, this changes the Wii!"); z2 = T("Nur starten, wenn du es brauchst.   A = starten   B = nein", "Only start it if you need it.   A = start   B = no"); f = GELB; }
			if (zustand == 6 && start_nr >= 0) { z1 = app_name(&apps[start_nr]); z2 = T("wird gestartet", "is starting"); }
			if (zustand == 4) { z1 = meldung; z2 = T("A = weiter", "A = continue"); f = GELB; }
			f32 h = 108, y = 480 - 40 - h + (1 - auf) * 40, b = 500;
			flaeche(BREIT / 2 - b / 2, y, b, h, 22, F((F3){34, 40, 78}, 0.94f * auf), F((F3){18, 22, 48}, 0.94f * auf));
			flaeche(BREIT / 2 - b / 2 + 26, y + h - 8, b - 52, 4, 1.9f, F(f, auf), F(f, auf));
			eingepasst(BREIT / 2, y + 14, 34, b - 40, WEISS, auf, z1);
			eingepasst(BREIT / 2, y + 62, 21, b - 30, GRAU, auf, z2);
			if (zustand == 2) {
				f32 p = fmodf(zeit * 0.9f, 1);
				for (int i = 0; i < 3; i++) schein(BREIT / 2 - b / 2 + 26 + (b - 52) * fmodf(p + i * 0.05f, 1), y + h - 6, 26, 10, f, 0.8f);
			}
		}
		if (last_an && lo_an) {
			char z[48];
			snprintf(z, sizeof z, T("Wii: %.0f %% Last, %.0f Bilder pro Sekunde", "Wii: %.0f %% load, %.0f frames per second"), last_p, last_b);
			text(44, 440, 22, 0, WEISS, 0.8f * weg, z);
		}
		if (hinweis > 0 && lo_an) {
			f32 a = fminf(1, hinweis) * weg;
			f32 b = fmaxf(textbreite(hin1, 22, false), textbreite(hin2, 22, false)) + 48, h = hin2[0] ? 78 : 46;
			b = fminf(b, BREIT - 60);
			flaeche(BREIT / 2 - b / 2, 440 - h, b, h, 18, F((F3){20, 24, 52}, 0.72f * a), F((F3){12, 14, 34}, 0.72f * a));
			eingepasst(BREIT / 2, 449 - h, 22, b - 40, WEISS, a, hin1);
			if (hin2[0]) eingepasst(BREIT / 2, 481 - h, 22, b - 40, (F3){196, 208, 230}, a, hin2);
		}
		// Leuchtpunkt: in der Lounge beim Zeigen immer da, nach 5 Sekunden Ruhe blendet er sich aus
		bool leuchtet = ir.valid && (!lo_an || zielt || (lo_an != 2 && diff_sec(ruhe, gettime()) < 5));
		punktda = lo_an ? punktda + (leuchtet - punktda) * 0.08f : leuchtet;
		if (punktda > 0.02f) {
			schein(zx, zy, 34, 34, mf, 0.55f * punktda);
			flaeche(zx - 6, zy - 6, 12, 12, 5.9f, F(WEISS, punktda), F(WEISS, punktda));
		}
		bild_zeigen();
	}
	schluss = 1;
	if (t != LWP_THREAD_NULL) LWP_JoinThread(t, NULL);
	VIDEO_SetBlack(TRUE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	GX_AbortFrame();
	GX_Flush();
	if (zustand == 3 && auftrag == 'A') SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	IO(shutdown);
	if (zustand == 6) USB_Deinitialize();   // sonst findet das naechste Programm den Stick nicht. Sonst weglassen, kann haengen
	WPAD_Shutdown();
	if (zustand == 6) app_starten();
	if (priiloader) zum_wiimenue(WORT_PRIILOADER);
	if (zustand == 3 || (zustand == 0 && !seite && stand[0] == WIIMENUE && !heim_raus)) zum_wiimenue(WORT_MENUE);
	exit(0);
}
