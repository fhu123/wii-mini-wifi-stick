#!/bin/bash
# wii-stick: macht aus einem Raspberry Pi Zero W / Zero 2 W oder Orange Pi Zero 2W einen USB-Stick mit WLAN-Zugang.
#
#   sudo bash wii-stick.sh setup     einmalig einrichten, Karte aufteilen und Schutz einschalten
#   sudo bash wii-stick.sh setup --einfach [GB]   ohne Aufteilung und Schutz: der Speicher ist eine grosse Datei
#   sudo wii-stick wii               Stick gehoert der Wii (Standard nach jedem Boot)
#   sudo wii-stick pc                Stick gehoert dem PC (Netzwerkfreigabe \\wiistick\wii)
#   sudo wii-stick aus               alles sauber schliessen und den Pi herunterfahren
#   sudo wii-stick groesser         nach Umzug auf groessere Karte: Speicher vergroessern
#   sudo wii-stick schlank          unnoetige Dienste abschalten (zurueck: normal)
#   sudo wii-stick umschalter DIR  Umschalten an der Wii einrichten (Dateien aus DIR)
#   sudo wii-stick schutz an|aus   System nur lesend starten, schuetzt bei hartem Ausschalten
#   sudo wii-stick status
#
# Es hat immer nur EINE Seite Zugriff. Gleichzeitiger Zugriff zerstoert das Dateisystem.
set -euo pipefail

IMG=/srv/wii-stick.img
MNT=/srv/wii
SCHALTER=/srv/wii-schalter.img            # Mini-Stick mit "Stick an Wii", solange der PC dran ist
BIN=/usr/local/sbin/wii-stick
NEUE_KARTE=/etc/wii-stick.neue-karte    # liegt nur im Image: beim ersten Start vergroessern
# Aufgeteilte Karte: System vorn, dahinter der Wii-Bereich. In der Datei steht sein erster Sektor R.
#   R ... R+2047   Inhaltsverzeichnis und Austauschplatz, so sieht die Wii einen ganzen Stick
#   ab R+2048      FAT32 "WII", zugleich Partition 3 der Karte (1 und 2 gehoeren dem System), so sieht Windows ein normales Laufwerk
BEREICH=/etc/wii-stick.bereich
ANFANG=12582912                         # das System bekommt die ersten 6 GB, dahinter beginnt der Wii-Bereich
GRUND=/srv/wii-grund                    # Grundausstattung fuer einen neuen Wii-Bereich
FEST=/media/fest                        # hier liegt das echte System, wenn der Schutz aktiv ist
W=; PLATTE=; P1=                        # nur beim Probelauf anders gesetzt
if [ -s "$BEREICH" ]; then IMG=/dev/wii-stick; fi

fehler() { echo "FEHLER: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || fehler "bitte mit sudo starten"

udc_state() { cat /sys/class/udc/*/state 2>/dev/null | head -n1 || true; }
udc_speed() { cat /sys/class/udc/*/current_speed 2>/dev/null | head -n1 || true; }
loop_dev()  { if [ "$IMG" = /dev/wii-stick ]; then if [ -L "$IMG" ]; then readlink -f "$IMG"; fi; else losetup -j "$IMG" -n -O NAME | head -n1; fi; }

usb_datei() { cat /sys/module/g_mass_storage/parameters/file 2>/dev/null || true; }
usb_weg()   {
    modprobe -r g_mass_storage 2>/dev/null || true
    if lsmod | grep -q '^g_mass_storage'; then fehler "USB-Modul laesst sich nicht entladen"; fi
}
usb_zeigen() { modprobe g_mass_storage file="$1" removable=1 stall=0 iSerialNumber="$2"; }
sperre()    { exec 9>/run/wii-stick.sperre; flock -w 60 9 || fehler "es wird gerade schon umgeschaltet"; }

geteilt() { [ "$IMG" = /dev/wii-stick ]; }
bereich_werte() {
    R=$(cat "$W$BEREICH"); [[ "$R" =~ ^[0-9]+$ ]] || fehler "$BEREICH ist ungueltig"
    if [ -z "$PLATTE" ]; then P1=$(findmnt -nvo SOURCE "$FEST" || findmnt -nvo SOURCE /); PLATTE=/dev/$(lsblk -no PKNAME "$P1"); fi
}
bereich_da()      { [ "$(dd if="$PLATTE" bs=512 skip=$((R+62)) count=1 status=none | tr -d '\0')" = WIISTICK-BEREICH ]; }
bereich_groesse() { echo $(( $(od -An -tu4 -j $((R*512+458)) -N 4 "$PLATTE") + 2048 )); }    # Sektoren mit Verzeichnis
bereich_auf() {   # der Wii-Bereich als eigenes Laufwerk /dev/wii-stick. Mit -P auch die Partition darin, nur fuer den PC:
                  # sonst liest Linux nach jedem Schreiben des Umschalters die Tabelle neu ein, jede Sekunde
    local l; bereich_werte
    bereich_da || fehler "Auf der Karte ist kein Wii-Bereich"
    l=$(losetup -f ${1:-} --show -o $((R*512)) --sizelimit $(( $(bereich_groesse) * 512 )) "$PLATTE")
    ln -sfn "$l" "$IMG"; udevadm settle
}
bereich_zu() { local l; l=$(loop_dev); if [ -n "$l" ]; then sync; losetup -d "$l"; fi; rm -f "$IMG"; }

einteilen() {   # erster Start: System auf feste Groesse, Rest wird der Wii-Bereich. Ein vorhandener bleibt, wie er ist.
    local d ns nr len neu=0 plan l="" m; bereich_werte; nr=${P1##*p}
    d=$(blockdev --getsz "$PLATTE")
    ns=$(sfdisk -d "$PLATTE" | sed -n 's/^[^ ]*p'"$nr"' *: *start= *\([0-9]*\),.*/\1/p')
    [ -n "$ns" ] && [ "$ns" -lt "$R" ] || fehler "Die Systempartition passt nicht"
    if bereich_da; then
        len=$(bereich_groesse)
        [ "$len" -ge 4194304 ] && [ $((R+len)) -le "$d" ] || fehler "Der vorhandene Wii-Bereich passt nicht auf die Karte, nichts veraendert"
        echo "Vorhandener Wii-Bereich gefunden, er bleibt unveraendert."
    else
        neu=1; len=$(( (d - 8192 - R) / 2048 * 2048 ))    # 4 MB am Ende frei: der Imager leert dort beim Neuaufspielen
        [ "$len" -ge 4194304 ] || fehler "Die Karte ist zu klein"
        [ -d "$W$GRUND" ] || fehler "Grundausstattung fehlt"
    fi
    plan=$(sfdisk -d "$PLATTE" | grep -v '^[^ ]*p3 *:' | sed "/^[^ ]*p$nr *:/s/size= *[0-9]*/size=$((R-ns))/"; echo "${PLATTE}p3 : start=$((R+2048)), size=$((len-2048)), type=c")
    sfdisk -q --no-reread --force --wipe never --wipe-partitions never "$PLATTE" <<< "$plan"
    partx -u --nr "$nr" "$PLATTE"; partx -u "$PLATTE" || echo "Hinweis: Partition 3 erscheint erst nach dem naechsten Start"
    resize2fs "$P1"
    if [ "$neu" = 1 ]; then
        echo "Lege den Wii-Bereich mit $((len/2097152)) GB an ..."
        l=$(losetup -fP --show -o $((R*512)) --sizelimit $((len*512)) "$PLATTE")
        m=$(mktemp -d -p /run); trap 'umount "'"$m"'" 2>/dev/null; losetup -d "'"$l"'" 2>/dev/null' EXIT
        dd if=/dev/zero of="$l" bs=1M count=2 conv=fsync status=none
        printf 'label: dos\nstart=2048, size=%s, type=c\n' $((len-2048)) | sfdisk -q "$l"; udevadm settle
        mkfs.vfat -F 32 -s 64 -n WII "${l}p1" >/dev/null
        mount -t vfat -o utf8 "${l}p1" "$m"; cp -r --preserve=timestamps "$W$GRUND/." "$m/"; umount "$m"
        sync; echo 3 > /proc/sys/vm/drop_caches
        mount -t vfat -o ro,utf8 "${l}p1" "$m"; diff -r "$W$GRUND" "$m" || fehler "Kopie weicht ab"
        umount "$m"; rmdir "$m"
        printf 'WIISTICK-BEREICH' | dd of="$l" bs=512 seek=62 conv=notrunc,sync,fsync status=none    # erst jetzt gilt er als fertig
        losetup -d "$l"; trap - EXIT
    fi
    sync; echo "EINTEILEN-OK: System $(( (R-ns)/2097152 )) GB, WII $((len/2097152)) GB"
}

freigeben() {   # PC-Seite sauber schliessen
    systemctl stop smbd 2>/dev/null || true
    sync
    if mountpoint -q "$MNT" && ! umount "$MNT"; then
        systemctl start smbd; fehler "Der Stick wird auf dem Pi oder PC noch benutzt."
    fi
    local l; l=$(loop_dev)
    if [ -n "$l" ]; then
        local rc=0; fsck.vfat -a "${l}p1" || rc=$?
        [ "$rc" -le 1 ] || echo "WARNUNG: fsck meldet Code $rc"
        if geteilt; then bereich_zu; else losetup -d "$l"; fi
    fi
}

modus_wii() {
    geteilt || [ -f "$IMG" ] || fehler "$IMG fehlt, zuerst setup ausfuehren"
    if [ "$(usb_datei)" = "$IMG" ]; then echo "Stick ist schon bei der Wii."; return; fi
    freigeben
    usb_weg
    if geteilt; then bereich_auf; fi
    usb_zeigen "$IMG" WIISTICK0001
    echo "Stick ist jetzt bei der Wii."
}

modus_pc() {
    if mountpoint -q "$MNT"; then echo "Stick ist schon beim PC."; return; fi
    # Im Wii-Menue laeuft die Verbindung mit full-speed, in Homebrew und Spielen mit high-speed
    if [ "$(udc_state)" = configured ] && [ "$(udc_speed)" != full-speed ] && [ "${1:-}" != --force ]; then
        fehler "Auf der Wii laeuft Homebrew oder ein Spiel. Erst zurueck ins Wii-Hauptmenue."
    fi
    usb_weg
    local l uid gid
    uid=$(stat -c %u "$MNT"); gid=$(stat -c %g "$MNT")
    if geteilt; then bereich_zu; bereich_auf -P; l=$(loop_dev); else l=$(losetup -fP --show "$IMG"); udevadm settle; fi
    mount -t vfat -o "uid=$uid,gid=$gid,umask=022,utf8" "${l}p1" "$MNT"
    systemctl start smbd
    if [ -f "$SCHALTER" ]; then usb_zeigen "$SCHALTER" WIISTICK0002 || echo "WARNUNG: Mini-Stick fuer die Wii fehlt"; fi
    echo "Stick ist jetzt beim PC: \\\\$(hostname)\\wii"
}

aus() {   # Pi sauber herunterfahren
    if mountpoint -q "$MNT"; then freigeben
    elif [ "$(udc_state)" = configured ] && [ "$(udc_speed)" != full-speed ] && [ "${1:-}" != --force ]; then
        fehler "Auf der Wii laeuft Homebrew oder ein Spiel. Erst zurueck ins Wii-Hauptmenue."
    fi
    sync
    echo "Der Pi faehrt jetzt herunter."
    systemctl poweroff
}

format_fat32() {   # $1 = Imagedatei in Endgroesse
    local l
    printf 'label: dos\nstart=2048, type=c\n' | sfdisk -q "$1"
    l=$(losetup -fP --show "$1"); udevadm settle
    mkfs.vfat -F 32 -s 64 -n WII "${l}p1"      # FAT32, 32-KB-Cluster
    losetup -d "$l"
}

aufraeumen() {   # Reste von umziehen loesen, auch nach einem Abbruch
    local d f l
    for d in /run/wii-alt /run/wii-neu; do
        if mountpoint -q "$d"; then umount "$d" || true; fi
        rmdir "$d" 2>/dev/null || true
    done
    for f in "$IMG" "$IMG.neu"; do
        for l in $(losetup -j "$f" -n -O NAME 2>/dev/null); do losetup -d "$l" || true; done
    done
}

umziehen() {   # $1 = neue Groesse in GB. Alt wird erst nach geprueftem Kopieren ersetzt.
    local a n
    trap aufraeumen EXIT
    rm -f "$IMG.neu"
    truncate -s "${1}G" "$IMG.neu"             # belegt zunaechst fast keinen Platz
    format_fat32 "$IMG.neu"
    mkdir -p /run/wii-alt /run/wii-neu
    a=$(losetup -rfP --show "$IMG"); n=$(losetup -fP --show "$IMG.neu"); udevadm settle
    mount -t vfat -o ro,utf8 "${a}p1" /run/wii-alt
    mount -t vfat -o utf8 "${n}p1" /run/wii-neu
    echo "Kopiere den Inhalt (kann einige Minuten dauern) ..."
    cp -r --preserve=timestamps /run/wii-alt/. /run/wii-neu/
    umount /run/wii-neu                        # erzwingt das Schreiben, Pruefung liest neu ein
    sync; echo 3 > /proc/sys/vm/drop_caches
    mount -t vfat -o ro,utf8 "${n}p1" /run/wii-neu
    echo "Pruefe die Kopie ..."
    diff -r /run/wii-alt /run/wii-neu || fehler "Kopie weicht ab, alter Speicher bleibt unveraendert"
    aufraeumen
    trap - EXIT
    mv "$IMG.neu" "$IMG"
    sync
}

groesser() {
    ! geteilt || fehler "Die Karte ist aufgeteilt, vergroessern ist nicht noetig"
    [ -f "$IMG" ] || fehler "$IMG fehlt, zuerst setup ausfuehren"
    if [ "$(udc_state)" = configured ] && [ "${1:-}" != --force ]; then
        fehler "Pi haengt an Wii oder PC. Bitte ans USB-Netzteil, oder im Wii-Menue bleiben und --force benutzen."
    fi
    modprobe -r g_mass_storage 2>/dev/null || true
    if lsmod | grep -q '^g_mass_storage'; then fehler "USB-Modul laesst sich nicht entladen"; fi
    freigeben

    local wurzel platte nr rc=0 aus alt frei belegt inhalt neu
    wurzel=$(findmnt -no SOURCE /)
    platte=/dev/$(lsblk -no PKNAME "$wurzel"); nr=$(cat "/sys/class/block/${wurzel#/dev/}/partition")
    aus=$(growpart "$platte" "$nr") || rc=$?
    echo "$aus"
    if [ "$rc" != 0 ] && [[ "$aus" != NOCHANGE* ]]; then fehler "Partition laesst sich nicht vergroessern"; fi
    resize2fs "$wurzel"

    rm -f "$IMG.neu"
    alt=$(( $(stat -c %s "$IMG") / 1073741824 ))
    belegt=$(( $(stat -c '%b * %B' "$IMG") / 1048576 ))
    frei=$(( $(df --output=avail -B1M / | tail -n1) ))
    neu=$(( (belegt + frei) / 1024 - 2 ))      # 2 GB bleiben fuer das System
    if [ "$neu" -gt "$alt" ]; then
        local l; l=$(losetup -rfP --show "$IMG"); udevadm settle
        mkdir -p /run/wii-alt; mount -t vfat -o ro "${l}p1" /run/wii-alt
        inhalt=$(( $(df --output=used -B1M /run/wii-alt | tail -n1) ))
        aufraeumen
        [ "$frei" -gt $((inhalt + 1024)) ] || fehler "zu wenig Platz: $inhalt MB Inhalt, $frei MB frei"
        echo "Vergroessere den Wii-Speicher von $alt auf $neu GB ..."
        umziehen "$neu"
    else
        echo "Der Wii-Speicher ist mit $alt GB schon so gross wie moeglich."
    fi
    fallocate -l "$(stat -c %s "$IMG")" "$IMG" # Platz fest reservieren
    modus_wii
    echo "Fertig. Wii-Speicher: $(( $(stat -c %s "$IMG") / 1073741824 )) GB"
}

erster_start() {   # Bei Fehler oder Stromausfall bleibt die Marke liegen, der naechste Start versucht es erneut
    if geteilt; then
        if "$BIN" einteilen; then rm -f "$NEUE_KARTE"; sync; fi
        modus_wii; return
    fi
    if "$BIN" groesser --force; then rm -f "$NEUE_KARTE"; sync
    else echo "WARNUNG: Vergroessern nicht moeglich, Stick laeuft in alter Groesse" >&2; modus_wii; fi
}

image_anlegen() {
    local frei gb
    frei=$(( $(df --output=avail -BG / | tail -n1 | tr -dc 0-9) ))
    gb=${1:-$((frei - 2))}
    [[ "$gb" =~ ^[0-9]+$ ]] || fehler "Groesse bitte als ganze Zahl in GB"
    [ "$gb" -ge 6 ]            || fehler "nur $frei GB frei; fuer Mario Kart braucht der Stick mindestens 6 GB"
    [ "$gb" -le $((frei - 1)) ] || fehler "nur $frei GB frei"

    rm -f "$IMG.neu"
    echo "Lege Stick mit $gb GB an ..."
    fallocate -l "${gb}G" "$IMG.neu"
    format_fat32 "$IMG.neu"
    mv "$IMG.neu" "$IMG"
}

# Fuer den Wii-Betrieb unnoetig. Maskieren loescht nichts und ist mit "normal" umkehrbar.
BALLAST="winbind.service samba-ad-dc.service NetworkManager-wait-online.service bluetooth.service
 rpi-eeprom-update.service udisks2.service e2scrub_reap.service apt-daily.timer apt-daily-upgrade.timer
 man-db.timer e2scrub_all.timer"

dienst_schreiben() {   # $1 = Wurzel des Systems, leer = laufendes System
    # Startet direkt nach dem Einhaengen der Karte, ohne auf WLAN und andere Dienste zu warten
    cat > "$1/etc/systemd/system/wii-stick.service" <<UNIT
[Unit]
Description=USB-Stick fuer die Wii
DefaultDependencies=no
RequiresMountsFor=/srv
After=systemd-remount-fs.service systemd-udevd.service
Conflicts=shutdown.target
Before=shutdown.target
[Service]
Type=oneshot
RemainAfterExit=yes
# /tmp kommt erst nach der Auslagerungsdatei, /run ist sofort da
Environment=TMPDIR=/run
ExecStart=$BIN wii
[Install]
WantedBy=multi-user.target
UNIT
}

bequem() {   # nur diese drei Befehle ohne Passwort erlauben
    local user=${SUDO_USER:-} t; [ -n "$user" ] && [ "$user" != root ] || fehler "als normaler Benutzer mit sudo starten"
    t=$(mktemp)
    echo "$user ALL=(root) NOPASSWD: $BIN pc, $BIN wii, $BIN aus" > "$t"
    visudo -cqf "$t" || { rm -f "$t"; fehler "Regel ungueltig"; }
    install -o 0 -g 0 -m 440 "$t" /etc/sudoers.d/wii-stick; rm -f "$t"
    echo "BEQUEM-OK. Umschalten geht jetzt ohne Passwort."
}

umschalter() {   # Umschalten an der Wii: Dienst und Mini-Stick
    local q=${1:-} l d n; d=$(mktemp -d); n="$SCHALTER.neu"
    [ -f "$q/wii-umschalter" ] && [ -f "$q/an-wii/boot.dol" ] || fehler "Ordner mit den Umschalt-Dateien angeben"
    [ "$(usb_datei)" != "$SCHALTER" ] || fehler "Stick ist beim PC. Erst: sudo wii-stick wii"
    rm -f "$n"; truncate -s 64M "$n"
    printf 'label: dos\nstart=2048, type=c\n' | sfdisk -q "$n"
    l=$(losetup -fP --show "$n"); udevadm settle
    mkfs.vfat -F 32 -s 1 -n SCHALTER "${l}p1" >/dev/null
    mount -t vfat "${l}p1" "$d"; mkdir -p "$d/apps"; cp -r "$q/an-wii" "$d/apps/stick_an_wii"
    if [ -d "$q/alles-aus" ]; then cp -r "$q/alles-aus" "$d/apps/alles_aus"; fi
    umount "$d"; rmdir "$d"; fsck.vfat -n "${l}p1"; losetup -d "$l"
    mv "$n" "$SCHALTER"
    if ! cmp -s "$0" "$BIN"; then cp "$BIN" "$BIN.vor-umschalter"; install -m 755 "$0" "$BIN"; fi
    install -m 755 "$q/wii-umschalter" /usr/local/sbin/wii-umschalter
    if [ -f "$q/fernbedienung.html" ]; then install -Dm 644 "$q/fernbedienung.html" /usr/local/share/wii-stick/fernbedienung.html; fi
    cat > /etc/systemd/system/wii-umschalter.service <<UNIT
[Unit]
Description=Umschalten des Sticks an der Wii
After=wii-stick.service
[Service]
ExecStart=/usr/local/sbin/wii-umschalter
Restart=always
RestartSec=5
[Install]
WantedBy=multi-user.target
UNIT
    if [ -f /etc/sudoers.d/wii-stick ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then bequem; fi
    systemctl daemon-reload; systemctl enable wii-umschalter.service
    if [ "${2:-}" != --spaeter ]; then systemctl restart wii-umschalter.service; fi
    sync; echo "UMSCHALTER-OK"
}

schlank() {   # $1 = Wurzel eines eingehaengten Images, leer = laufendes System
    local w=${1:-} d; w=${w%/}
    [ -f "$w/etc/systemd/system/wii-stick.service" ] || fehler "kein Wii-Stick-System: ${w:-/}"
    dienst_schreiben "$w"
    if [ -d "$w/etc/cloud" ]; then touch "$w/etc/cloud/cloud-init.disabled"; fi
    for d in $BALLAST; do systemctl --root="${w:-/}" mask "$d"; done
    if grep -qE '^(passwd|group):.*winbind' "$w/etc/nsswitch.conf"; then
        cp "$w/etc/nsswitch.conf" "$w/etc/nsswitch.conf.vor-wii-stick"
        sed -i -E '/^(passwd|group):/s/[[:space:]]+winbind//' "$w/etc/nsswitch.conf"
    fi
    sync; echo "SCHLANK-OK. Wirkt nach dem naechsten Neustart."
}

normal() {   # macht schlank rueckgaengig, der fruehe Start des Speichers bleibt
    local d
    rm -f /etc/cloud/cloud-init.disabled
    for d in $BALLAST; do systemctl unmask "$d"; done
    if [ -f /etc/nsswitch.conf.vor-wii-stick ]; then mv /etc/nsswitch.conf.vor-wii-stick /etc/nsswitch.conf; fi
    sync; echo "Alle Dienste sind nach dem naechsten Neustart wieder da."
}

startdatei() {   # hier stehen die Startbefehle: Raspberry cmdline.txt, Orange Pi orangepiEnv.txt. $1 = Wurzel des echten Systems
    local d; for d in /boot/firmware/cmdline.txt /boot/cmdline.txt "$1/boot/orangepiEnv.txt"; do
        if [ -f "$d" ] && ! grep -q '^DO NOT EDIT' "$d"; then echo "$d"; return; fi; done
    fehler "Startdatei nicht gefunden"
}

schutz() {   # System nur lesend starten, dann schadet hartes Ausschalten nicht. Wirkt nach dem naechsten Neustart
    local f="" b="" s an=/etc/wii-schutz.an i=init=/usr/local/sbin/wii-schutz
    if mountpoint -q "$FEST"; then f=$FEST; fi
    case "${1:-}" in
        an|aus) ;;
        *) if [ -n "$f" ]; then echo "Schutz: aktiv"; else echo "Schutz: nicht aktiv"; fi
           if [ -e "$f$an" ]; then echo "Naechster Start: geschuetzt"; else echo "Naechster Start: normal"; fi; return ;;
    esac
    geteilt || fehler "Der Schutz geht nur mit einer aufgeteilten Karte"
    [ -x "$f/usr/local/sbin/wii-schutz" ] || fehler "wii-schutz fehlt"
    s=$(startdatei "$f")
    if [[ "$s" == */cmdline.txt ]]; then b=$(findmnt -no TARGET -T "$s"); [ "$b" != / ] || b=; fi
    if [ -n "$f" ]; then
        trap 'sync; mount -o remount,ro "'"$f"'"; [ -z "'"$b"'" ] || mount -o remount,ro "'"$b"'"' EXIT
        mount -o remount,rw "$f"; [ -z "$b" ] || mount -o remount,rw "$b"
    fi
    if [ "$1" = an ]; then
        if ! grep -qF "$i" "$s"; then
            [ -e "$s.vor-schutz" ] || cp "$s" "$s.vor-schutz"
            cp "$s" "$s.neu"
            if [[ "$s" == */cmdline.txt ]]; then ! grep -qE '(^| )init=' "$s" || fehler "In $s steht schon ein anderes init="
                sed -i "1s|[[:space:]]*\$| $i|" "$s.neu"
            elif grep -q '^extraargs=' "$s.neu"; then sed -i "s|^extraargs=.*|& $i|" "$s.neu"
            else [ -z "$(tail -c1 "$s.neu")" ] || echo >> "$s.neu"; echo "extraargs=$i" >> "$s.neu"; fi
            sync; mv "$s.neu" "$s"
        fi
        # Name des Laufwerks fuer den Notausgang kein-schutz.txt, beim Orange Pi gibt es keins
        if [ -n "$b" ]; then lsblk -no LABEL "$(findmnt -no SOURCE "$b")" > "$f$an"; else : > "$f$an"; fi
    else rm -f "$f$an"; fi
    sync; echo "SCHUTZ-OK: $1, wirkt nach dem naechsten Neustart"
}

kann_teilen() {   # Ist hinter dem System noch Platz fuer den Wii-Bereich?
    local w p nr d ende
    w=$(findmnt -nvo SOURCE /); p=/dev/$(lsblk -no PKNAME "$w"); nr=${w##*p}
    [[ "$w" == /dev/mmcblk*p[12] ]] || { echo "Das System liegt nicht auf einer normalen Speicherkarte."; return 1; }
    ende=$(( $(cat "/sys/class/block/${w#/dev/}/start") + $(cat "/sys/class/block/${w#/dev/}/size") )); d=$(blockdev --getsz "$p")
    if [ "$ende" -gt "$ANFANG" ]; then echo "Das System hat sich schon auf die ganze Karte ausgebreitet."; return 1; fi
    if [ "$d" -lt $((ANFANG + 8192 + 4194304)) ]; then echo "Die Karte ist zu klein."; return 1; fi
    if sfdisk -d "$p" | grep -E '^[^ ]*p[0-9]+ *:' | grep -vE "^[^ ]*p[1$nr] *:" | grep -q .; then echo "Auf der Karte ist schon eine weitere Partition."; return 1; fi
}

aufteilen() {   # $1 = Ordner mit den Programmen. Ein Wii-Bereich von frueher wird erkannt und bleibt, wie er ist.
    local q=$1 z
    install -m 755 "$q/wii-schutz" /usr/local/sbin/wii-schutz
    rm -rf "$GRUND.neu"; mkdir -p "$GRUND.neu/apps"
    for z in cockpit:cockpit an-pc:stick_an_pc alles-aus:alles_aus; do cp -r "$q/${z%%:*}" "$GRUND.neu/apps/${z#*:}"; done
    rm -rf "$GRUND"; mv "$GRUND.neu" "$GRUND"
    echo "$ANFANG" > "$BEREICH.neu"; sync
    mv "$BEREICH.neu" "$BEREICH"; IMG=/dev/wii-stick
    # eigener Aufruf, damit das Programm beim ersten Fehler anhaelt
    if ! bash "$0" einteilen; then rm -f "$BEREICH"; fehler "Aufteilen hat nicht geklappt"; fi
    # Daten der Wii schnell auf die Karte schreiben
    printf 'vm.dirty_expire_centisecs = 500\nvm.dirty_writeback_centisecs = 200\n' > /etc/sysctl.d/90-wii-stick.conf
    # Auslagern nur im Arbeitsspeicher, die Karte ist spaeter schreibgeschuetzt
    if [ -d /etc/rpi ]; then mkdir -p /etc/rpi/swap.conf.d; printf '[Main]\nMechanism=zram\n' > /etc/rpi/swap.conf.d/90-wii-stick.conf; fi
}

orange_pi() {   # nur Orange Pi Zero 2W: WLAN-Chip bleibt manchmal haengen, Bluetooth teilt sich mit ihm die Antenne
    local q=$1/orangepi
    if grep -q 'commit=600' /etc/fstab; then cp /etc/fstab /etc/fstab.vor-wii-stick; sed -i 's/commit=600/commit=5/' /etc/fstab; fi
    install -m 755 "$q/wlan-waechter" /usr/local/sbin/wlan-waechter
    install -m 644 "$q/wlan-waechter.service" /etc/systemd/system/wlan-waechter.service
    echo "blacklist sprdbt_tty" > /etc/modprobe.d/wii-stick-bluetooth.conf
    if [ -f /etc/modules ]; then sed -i 's/^sprdbt_tty/# sprdbt_tty/' /etc/modules; fi
    systemctl daemon-reload; systemctl enable wlan-waechter.service
}

setup() {
    local user=${SUDO_USER:-} q cfg="" einfach=0 grund_nein f
    [ -n "$user" ] && [ "$user" != root ] || fehler "als normaler Benutzer mit sudo starten"
    q=$(cd "$(dirname "$0")" && pwd)
    for f in wii-schutz wii-umschalter cockpit/boot.dol an-pc/boot.dol an-wii/boot.dol alles-aus/boot.dol; do [ -f "$q/$f" ] || fehler "$q/$f fehlt, bitte den ganzen Ordner kopieren"; done
    if mountpoint -q "$FEST"; then fehler "Der Schutz ist aktiv. Erst: sudo wii-stick schutz aus, dann neu starten"; fi
    if geteilt && [ "${1:-}" = --einfach ]; then fehler "Die Karte ist schon aufgeteilt"; fi
    if [ "${1:-}" = --einfach ]; then einfach=1; shift; fi
    if [ -f /srv/wii-stick.img ]; then einfach=1; fi          # schon frueher ohne Aufteilung eingerichtet
    if ! grep -q 'OrangePi Zero2 W' /proc/device-tree/model; then
        cfg=/boot/firmware/config.txt; [ -f "$cfg" ] || cfg=/boot/config.txt
        [ -f "$cfg" ] || fehler "config.txt nicht gefunden"
    fi
    if [ $einfach = 0 ] && ! geteilt && ! grund_nein=$(kann_teilen); then
        echo "$grund_nein" >&2
        fehler "Aufteilen geht so nicht, nichts veraendert. Entweder das System neu aufspielen und vor dem ersten Start das Vergroessern abschalten (siehe README), oder ohne Schutz einrichten: setup --einfach"
    fi

    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y samba samba-common-bin dosfstools fdisk avahi-daemon cloud-guest-utils

    if geteilt; then install -m 755 "$q/wii-schutz" /usr/local/sbin/wii-schutz; echo "Die Karte ist schon aufgeteilt, das bleibt so."
    elif [ $einfach = 0 ]; then aufteilen "$q"
    elif [ -e "$IMG" ]; then echo "$IMG existiert schon und wird unveraendert weiterverwendet."
    else image_anlegen "${1:-}"; fi

    install -d -o "$user" -g "$(id -gn "$user")" "$MNT"

    if [ -z "$cfg" ]; then orange_pi "$q"
    elif ! grep -q '# wii-stick' "$cfg"; then
        cp "$cfg" "$cfg.vor-wii-stick"
        printf '\n[all]\n# wii-stick\ndtoverlay=dwc2,dr_mode=peripheral\n' >> "$cfg"
    fi

    # WLAN nicht schlafen legen: Strom ist genug da, sonst findet der PC den Namen manchmal nicht
    if [ -d /etc/NetworkManager/conf.d ]; then printf '[connection]\nwifi.powersave=2\n' > /etc/NetworkManager/conf.d/zz-wii-stick.conf; fi

    if ! grep -q '^\[wii\]' /etc/samba/smb.conf; then
        printf '\n[wii]\n   path = %s\n   valid users = %s\n   read only = no\n' "$MNT" "$user" >> /etc/samba/smb.conf
    fi
    systemctl disable --now smbd nmbd 2>/dev/null || true
    if [ -t 0 ]; then
        echo "Passwort fuer die Netzwerkfreigabe festlegen (es wird nicht angezeigt):"
        until smbpasswd -a "$user"; do echo "Bitte noch einmal."; done
    else
        echo "Freigabe-Passwort fehlt noch:  sudo smbpasswd -a $user"
    fi

    install -m 755 "$0" "$BIN"
    dienst_schreiben ""
    systemctl daemon-reload
    systemctl enable wii-stick.service
    umschalter "$q" --spaeter
    bequem
    if [ $einfach = 0 ]; then schlank; schutz an; fi
    echo
    echo "SETUP-OK. Jetzt neu starten:  sudo reboot"
    if [ $einfach = 1 ]; then echo "Danach die Programme auf den Stick kopieren, siehe README."; fi
}

case "${1:-}" in
    setup)  setup "${2:-}" "${3:-}" ;;
    wii)    sperre; if [ -e "$NEUE_KARTE" ]; then erster_start; else modus_wii; fi ;;
    pc)     sperre; modus_pc "${2:-}" ;;
    groesser) groesser "${2:-}" ;;
    aus)    sperre; aus "${2:-}" ;;
    schlank) schlank "${2:-}" ;;
    normal) normal ;;
    bequem) bequem ;;
    schutz) schutz "${2:-}" ;;
    umschalter) umschalter "${2:-}" "${3:-}" ;;
    einteilen) PLATTE=${2:-}; P1=${3:-}; W=${4:-}; einteilen ;;     # Angaben nur beim Probelauf
    status) if mountpoint -q "$MNT"; then echo "Modus: PC"; df -h "$MNT"
            elif lsmod | grep -q '^g_mass_storage'; then echo "Modus: Wii, USB-Status: $(udc_state)"
            else echo "Modus: keiner"; fi ;;
    *)      sed -n '2,16p' "$0"; exit 1 ;;
esac
