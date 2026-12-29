// Programme vom Stick: Liste aus /apps lesen, Bilder laden, starten
enum { SEITEN = 4, MAXAPPS = 48, PUFFER = 12 * 1024 * 1024 };
static bool englisch;                    // jeder Text steht zweimal da: deutsch, englisch
#define T(d, e) (englisch ? (e) : (d))
static const char *seitenname[SEITEN][2] = {{"Cockpit", "Cockpit"}, {"Spiele", "Games"}, {"Klassiker", "Classics"}, {"Tools", "Tools"}};
typedef struct { char ordner[48], name[64], info[96], arg[256]; u8 *bild; GXTexObj tex; u8 seite, warnung, rang; const char *zname[2], *zinfo[2]; } App;      // zname, zinfo: eigene Texte in beiden Sprachen
static App apps[MAXAPPS];
#define FASSUNG 3.6                      // muss zur <version> in meta.xml passen
static bool aus_wii;                     // laeuft aus dem Speicher der Wii, nicht vom Stick
static volatile int neue_fassung;        // auf dem Stick liegt ein neueres Cockpit
static volatile int beim_pc;             // der kleine Ersatz-Stick steckt, die Spiele sind beim PC
static volatile int napps, apps_fertig, lade_nr = -1, lade_ok;
static u8 *puffer;                       // im grossen Speicher, dort landet das Programm vor dem Start

// Bekannte Programme: Seite, Warnung, eigener Text. Alles andere kommt zu den Tools.
static const struct { const char *ordner; u8 seite, warnung; const char *name[2], *info[2]; } bekannt[] = {
	{"wiiflow", 1, 0, {"WiiFlow", "WiiFlow"}, {"Wii-Spiele mit Covern aussuchen", "Pick Wii games by their covers"}},
	{"usbloader_gx", 1, 0, {"USB Loader GX", "USB Loader GX"}, {"Wii-Spiele, andere Ansicht", "Wii games, a different view"}},
	{"nintendont", 1, 0, {"Nintendont", "Nintendont"}, {"GameCube-Spiele", "GameCube games"}},
	{"fceugx", 2, 0, {"NES", "NES"}, {"Nintendo Entertainment System", "Nintendo Entertainment System"}},
	{"snes9xgx", 2, 0, {"Super Nintendo", "Super Nintendo"}, {"Spiele aus dem Ordner Super Nintendo", "Games from the Super Nintendo folder"}},
	{"vbagx", 2, 0, {"Game Boy", "Game Boy"}, {"Game Boy, Color und Advance", "Game Boy, Color and Advance"}},
	{"genplus-gx", 2, 0, {"Mega Drive", "Mega Drive / Genesis"}, {"Mega Drive und Master System", "Mega Drive and Master System"}},
	{"wii2600", 2, 0, {"Atari 2600", "Atari 2600"}, {"Der Klassiker von 1977", "The classic from 1977"}},
	{"cleanrip", 3, 0, {"CleanRip", "CleanRip"}, {"Eigene Discs sichern", "Back up your own discs"}},
	{"nanddumper_ios", 3, 0, {"NAND-Sicherung", "NAND backup"}, {"Sicherung vom Speicher der Wii anlegen", "Back up the memory of the Wii"}},
	{"wiiflow_channel_installer", 3, 1, {NULL, NULL}, {NULL, NULL}},
	{"priiloader", 3, 1, {NULL, NULL}, {NULL, NULL}},
	{"d2x-cios-installer-mini", 3, 1, {NULL, NULL}, {NULL, NULL}},
};
static const char *versteckt[] = {"cockpit", "stick_an_pc", "stick_an_wii", "alles_aus"};

static const char *app_name(const App *a) { return a->zname[0] ? a->zname[englisch] : a->name; }
static const char *app_info(const App *a) { return a->zinfo[0] ? a->zinfo[englisch] : a->info; }

static void puffer_holen(void) {
	puffer = (u8 *)(((u32)SYS_GetArena2Lo() + 31) & ~31);
	SYS_SetArena2Lo(puffer + PUFFER);
}

static void xml(const char *t, const char *marke, char *ziel, int n) {
	char a[32];
	snprintf(a, sizeof a, "<%s>", marke);
	const char *p = strstr(t, a);
	if (!p) return;
	p += strlen(a);
	while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
	while (*p && *p != '<' && --n > 0) {
		if (!strncmp(p, "&amp;", 5)) { *ziel++ = '&'; p += 5; }
		else *ziel++ = *p++;
	}
	*ziel = 0;
}

static int datei(const char *pfad, void *ziel, int max) {
	FILE *f = fopen(pfad, "rb");
	if (!f) return -1;
	int n = 0, r;
	while (n < max && (r = fread((u8 *)ziel + n, 1, max - n > 65536 ? 65536 : max - n, f)) > 0) n += r;
	fclose(f);
	return n;
}

static void bild_laden(App *a, const u8 *d, int n) {      // PNG auf 128x48 bringen, Kachelformat RGBA8
	png_image p;
	memset(&p, 0, sizeof p);
	p.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_memory(&p, d, n)) return;
	p.format = PNG_FORMAT_RGBA;
	if (p.width > 640 || p.height > 480) { png_image_free(&p); return; }
	u8 *q = malloc(PNG_IMAGE_SIZE(p)), *z = memalign(32, 128 * 48 * 4);
	if (!q || !z || !png_image_finish_read(&p, NULL, q, 0, NULL)) { png_image_free(&p); free(q); free(z); return; }
	int w = p.width, h = p.height;
	for (int y = 0; y < 48; y++) for (int x = 0; x < 128; x++) {
		u8 *c = q + ((y * h / 48) * w + x * w / 128) * 4;
		int k = ((y / 4) * 32 + x / 4) * 64 + ((y & 3) * 4 + (x & 3)) * 2;
		z[k] = c[3]; z[k + 1] = c[0]; z[k + 32] = c[1]; z[k + 33] = c[2];
	}
	free(q);
	DCFlushRange(z, 128 * 48 * 4);
	GX_InitTexObj(&a->tex, z, 128, 48, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
	a->bild = z;
}

static int nach_rang(const void *a, const void *b) {
	const App *x = a, *y = b;
	return x->rang != y->rang ? x->rang - y->rang : strcasecmp(x->name, y->name);
}

static void apps_lesen(DISC_INTERFACE *geraet) {
	int n = 0;
	char pfad[128];
	DIR *d = fatMountSimple("usb", geraet) ? opendir("usb:/apps") : NULL;
	struct dirent *e;
	bool neuer = false, zur_wii = false, zum_pc = false;
	while (d && n < MAXAPPS - 2 && (e = readdir(d))) {
		if (e->d_name[0] == '.' || strlen(e->d_name) > 47) continue;
		bool weg = false;
		for (u32 i = 0; i < sizeof versteckt / sizeof *versteckt; i++) weg |= !strcasecmp(e->d_name, versteckt[i]);
		zur_wii |= !strcasecmp(e->d_name, "stick_an_wii");      // auf dem grossen Stick liegen beide, auf dem kleinen Ersatz-Stick nur dieses
		zum_pc |= !strcasecmp(e->d_name, "stick_an_pc");
		if (aus_wii && !strcasecmp(e->d_name, "cockpit")) {
			char v[16] = "";
			int l = datei("usb:/apps/cockpit/meta.xml", puffer, 65535);
			if (l > 0) { puffer[l] = 0; xml(strstr((char *)puffer, "<app") ? strstr((char *)puffer, "<app") : "", "version", v, sizeof v); }
			neuer = atof(v) > FASSUNG + 0.001;
		}
		if (weg) continue;
		App *a = &apps[n];
		memset(a, 0, sizeof *a);
		strcpy(a->ordner, e->d_name);
		snprintf(pfad, sizeof pfad, "usb:/apps/%s/boot.dol", a->ordner);
		FILE *f = fopen(pfad, "rb");
		if (!f) continue;
		fclose(f);
		strcpy(a->name, a->ordner);
		a->seite = 3; a->rang = 100;
		snprintf(pfad, sizeof pfad, "usb:/apps/%s/meta.xml", a->ordner);
		int l = datei(pfad, puffer, 65535);
		if (l > 0) {
			puffer[l] = 0;
			xml((char *)puffer, "name", a->name, sizeof a->name);
			xml((char *)puffer, "short_description", a->info, sizeof a->info);
			char *o = a->arg, *t = (char *)puffer;      // Argumente, je eins mit Nullbyte beendet
			while ((t = strstr(t, "<arg>")) && a->arg + sizeof a->arg - o > 2) {
				*o = 0;
				xml(t, "arg", o, a->arg + sizeof a->arg - o - 1);
				o += strlen(o) + 1;
				t += 5;
			}
		}
		for (u32 i = 0; i < sizeof bekannt / sizeof *bekannt; i++) if (!strcasecmp(a->ordner, bekannt[i].ordner)) {
			a->seite = bekannt[i].seite; a->warnung = bekannt[i].warnung; a->rang = i;
			for (int j = 0; j < 2 && bekannt[i].name[0]; j++) { a->zname[j] = bekannt[i].name[j]; a->zinfo[j] = bekannt[i].info[j]; }
			if (bekannt[i].name[0]) strcpy(a->name, bekannt[i].name[0]);
		}
		snprintf(pfad, sizeof pfad, "usb:/apps/%s/icon.png", a->ordner);
		l = datei(pfad, puffer, 1024 * 1024);
		if (l > 0) bild_laden(a, puffer, l);
		n++;
	}
	if (d) closedir(d);
	bool pc = zur_wii && !zum_pc;
	App *s = &apps[n++];                     // Umschalten steht als erster Punkt bei den Tools, ohne Ordner
	memset(s, 0, sizeof *s);
	s->zname[0] = pc ? "Stick an Wii" : "Stick an PC";
	s->zname[1] = pc ? "Stick to Wii" : "Stick to PC";
	s->zinfo[0] = pc ? "Spiele wieder an die Wii geben" : "Spiele vom PC oder Laptop aufspielen";
	s->zinfo[1] = pc ? "Give the games back to the Wii" : "Copy games from your PC or laptop";
	s->seite = 3;
	qsort(apps, n, sizeof *apps, nach_rang);
	napps = n;
	if (neuer) {
		App *a = &apps[MAXAPPS - 1];
		memset(a, 0, sizeof *a);
		strcpy(a->ordner, "cockpit");
		a->zname[0] = "Neues Cockpit"; a->zname[1] = "New Cockpit";
		neue_fassung = 1;
	}
	beim_pc = pc;
	apps_fertig = 1;
}

// ---- Start: kleine Routine im grossen Speicher schreibt das Programm an seinen Platz und springt hinein
asm(".text\n.balign 32\n.globl sprung_a\nsprung_a:\n"
	"1: lwz 5,0(3)\n cmpwi 5,0\n beq 9f\n lwz 6,4(3)\n lwz 7,8(3)\n addi 3,3,12\n"
	" addi 7,7,3\n srwi. 7,7,2\n beq 1b\n mtctr 7\n mr 8,5\n li 9,0\n cmpwi 6,0\n beq 3f\n"
	"2: lwz 9,0(6)\n addi 6,6,4\n stw 9,0(5)\n addi 5,5,4\n bdnz 2b\n b 4f\n"
	"3: stw 9,0(5)\n addi 5,5,4\n bdnz 3b\n"
	"4: clrrwi 8,8,5\n"
	"5: dcbst 0,8\n sync\n icbi 0,8\n addi 8,8,32\n cmplw 8,5\n blt 5b\n b 1b\n"
	"9: sync\n isync\n mtctr 4\n bctr\n.globl sprung_e\nsprung_e:\n");
extern const u8 sprung_a[], sprung_e[];
static u32 tabelle_n;
#define ENDE (puffer + PUFFER - 16384)      // hinter dem Programm: Tabelle, Argumente, Routine

static u32 w32(u32 o) { return *(u32 *)(puffer + o); }

static bool platz_ok(u32 ziel, u32 len) {
	return ziel >= 0x80003400 && len < 0x1800000 && ziel + len <= 0x81800000;
}

static void apps_laden(void) {
	int nr = lade_nr;
	if (nr < 0) return;
	App *a = &apps[nr];
	char pfad[128];
	snprintf(pfad, sizeof pfad, "usb:/apps/%s/boot.dol", a->ordner);
	u32 *t = (u32 *)ENDE, len = datei(pfad, puffer, PUFFER - 16384);
	bool gut = (int)len > 256 && len < PUFFER - 16384;
	tabelle_n = 0;
	u32 start = gut ? w32(0xE0) : 0, bss = gut ? w32(0xD8) : 0, bl = gut ? w32(0xDC) : 0;
	if (gut && bl) {
		gut = platz_ok(bss, bl);
		t[tabelle_n++] = bss; t[tabelle_n++] = 0; t[tabelle_n++] = bl;
	}
	bool drin = false;
	for (int i = 0; i < 18 && gut; i++) {
		u32 o = w32(i * 4), z = w32(0x48 + i * 4), l = w32(0x90 + i * 4);
		if (!l) continue;
		gut = platz_ok(z, l) && o < len && l <= len - o && !(o & 3) && !(z & 3);
		if (gut && start >= z && start + 32 <= z + l) {
			drin = true;
			u32 *k = (u32 *)(puffer + o + (start - z));
			if (k[1] == 0x5F617267) {             // "_arg": Pfad und Argumente mitgeben
				char *c = (char *)ENDE + 4096, *c0 = c;
				c += sprintf(c, "usb:/apps/%s/boot.dol", a->ordner) + 1;
				int n = 1;
				for (char *q = a->arg; q < a->arg + sizeof a->arg && *q; q += strlen(q) + 1) { strcpy(c, q); c += strlen(q) + 1; n++; }
				*c = 0;
				k[2] = 0x5F617267; k[3] = (u32)c0; k[4] = c - c0; k[5] = n;
			}
		}
		t[tabelle_n++] = z; t[tabelle_n++] = (u32)puffer + o; t[tabelle_n++] = l;
	}
	t[tabelle_n] = 0;
	lade_nr = -1;
	lade_ok = gut && drin ? 1 : -1;
}

static void app_starten(void) {
	u8 *r = ENDE + 8192;
	memcpy(r, sprung_a, sprung_e - sprung_a);
	DCFlushRange(puffer, PUFFER);
	ICInvalidateRange(r, 4096);
	u32 start = w32(0xE0);
	fatUnmount("usb:");
	SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
	IRQ_Disable();
	((void (*)(void *, u32))r)(ENDE, start);
}
