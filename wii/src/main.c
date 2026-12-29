// "Stick an PC" / "Stick an Wii" / "Alles aus": bittet den Raspberry Pi, den USB-Stick
// umzuschalten oder herunterzufahren (dann schaltet sich danach auch die Wii aus).
// Schreibt nur Sektor 64 (freier Platz vor der ersten Partition), und nur, wenn dort
// schon die Kennung des Pi steht. Fremde USB-Geraete bleiben so unberuehrt.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <gccore.h>
#include <ogc/conf.h>
#include <wiiuse/wpad.h>
#include <sdcard/wiisd_io.h>
#include <ogc/usbstorage.h>

#ifdef DISK_NEU                      // neuere libogc uebergibt das Geraet als ersten Wert
#define IO(f, ...) usb->f(usb, ##__VA_ARGS__)
#else
#define IO(f, ...) usb->f(__VA_ARGS__)
#endif
static bool englisch;              // richtet sich nach der Sprache der Wii
#define T(d, e) (englisch ? (e) : (d))
#define SEKTOR 64
#define KENNUNG "WIISTICK-SCHALT1"

static u8 buf[512] ATTRIBUTE_ALIGN(32);
static DISC_INTERFACE *usb = (DISC_INTERFACE *)&__io_usbstorage;

static bool lesen(void) { return IO(readSectors, SEKTOR, 1, buf) && !memcmp(buf, KENNUNG, 16); }

static bool wunsch(u8 w) {
	if (!lesen()) return false;
	buf[16] = w;
	buf[17] = 'B';
	return IO(writeSectors, SEKTOR, 1, buf);
}

static u32 tasten(void) {
	u32 t = 0;
	WPAD_ScanPads();
	PAD_ScanPads();
	for (int i = 0; i < 4; i++) t |= WPAD_ButtonsDown(i);
	if (PAD_ButtonsDown(0) & PAD_BUTTON_START) t |= WPAD_BUTTON_HOME;
	else if (PAD_ButtonsDown(0)) t |= WPAD_BUTTON_A;
	VIDEO_WaitVSync();
	return t;
}

// Der Pi faehrt herunter: warten, bis er vom USB verschwindet, dann noch Zeit zum Speichern geben
static void alles_aus(void) {
	printf(T("\n   Der Pi faehrt herunter. Bitte nichts ausschalten ...\n", "\n   The Pi is shutting down. Please do not switch anything off ...\n"));
	int weg = 0;
	for (int s = 0; s < 45 && weg < 3; s++) {
		sleep(1);
		weg = lesen() ? 0 : weg + 1;
	}
	for (int s = 15; s > 0; s--) {
		printf(T("\r   Die Wii schaltet sich in %2d Sekunden aus. ", "\r   The Wii switches off in %2d seconds. "), s);
		fflush(stdout);
		sleep(1);
	}
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
}

static void ende(const char *text) {
	printf(T("\n   %s\n\n   Taste druecken: zurueck zum Homebrew Channel.\n", "\n   %s\n\n   Press a button: back to the Homebrew Channel.\n"), text);
	while (!tasten()) {}
	IO(shutdown);
	exit(0);
}

int main(void) {
	VIDEO_Init();
	WPAD_Init();
	PAD_Init();
	CONF_Init();
	englisch = CONF_GetLanguage() != CONF_LANG_GERMAN;
	GXRModeObj *m = VIDEO_GetPreferredMode(NULL);
	void *bild = MEM_K0_TO_K1(SYS_AllocateFramebuffer(m));
	console_init(bild, 20, 20, m->fbWidth, m->xfbHeight, m->fbWidth * VI_DISPLAY_PIX_SZ);
	VIDEO_Configure(m);
	VIDEO_SetNextFramebuffer(bild);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	VIDEO_WaitVSync();

	printf("\n\n\n   %s\n   ============\n\n   %s\n", ZIEL == 'P' ? T("STICK AN PC", "STICK TO PC") : ZIEL == 'W' ? T("STICK AN WII", "STICK TO WII") : T("ALLES AUS", "ALL OFF"), T("Suche den Pi ...", "Looking for the Pi ..."));

	bool da = false;
	for (int i = 0; i < 20 && !da; i++) {
		da = IO(startup) && IO(isInserted);
		if (!da) usleep(500000);
	}
	if (!da) ende(T("Kein USB-Stick gefunden.", "No USB stick found."));
	if (!lesen()) ende(T("Der Pi ist noch nicht bereit. Bitte gleich nochmal starten.", "The Pi is not ready yet. Please try again in a moment."));
	if (!wunsch(ZIEL)) ende(T("Der Wunsch konnte nicht geschrieben werden.", "The request could not be written."));
	printf(T("   Warte auf den Pi ...  (HOME = abbrechen)\n", "   Waiting for the Pi ...  (HOME = cancel)\n"));

	bool kopiert = false;
	for (int bilder = 1;; bilder++) {
		if (tasten() & WPAD_BUTTON_HOME) {
			wunsch(0);
			ende(T("Abgebrochen.", "Cancelled."));
		}
		if (bilder % 30) continue;
		if (!lesen()) ende(T("Verbindung zum Pi verloren.", "Lost the connection to the Pi."));
		if (buf[17] == 'O') break;
		if (buf[17] == 'K' && !kopiert) {
			kopiert = true;
			printf(T("\n   Der PC kopiert noch. Es geht weiter, sobald er fertig ist.\n", "\n   The PC is still copying. It continues once that is done.\n"));
		}
		if (!kopiert && bilder > 60 * 20) {
			wunsch(0);
			ende(T("Der Pi antwortet nicht.", "The Pi does not answer."));
		}
	}
	if (ZIEL == 'A') alles_aus();
	IO(shutdown);
	printf(T("\n   OK! Es geht zurueck ins Wii-Menue.\n\n   Bitte dort etwa 15 Sekunden warten.\n", "\n   OK! Going back to the Wii Menu.\n\n   Please wait there for about 15 seconds.\n"));
	sleep(4);
	SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
	return 0;
}
