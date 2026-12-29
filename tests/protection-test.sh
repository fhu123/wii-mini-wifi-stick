#!/bin/bash
# Test ohne root in eigenem Namensraum mit kleinem Kunst-System: bash protection-test.sh ../pi/wii-schutz
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
Q=$1; B=$(mktemp -d /tmp/schutz.XXXXXX); trap 'rm -rf "$B"' EXIT; rc=0
bau() { rm -rf "$B/w"; mkdir -p "$B/w"/{usr/bin,usr/lib,dev,proc,sys,run,mnt,media,etc,srv,schutz-probe}; ln -s usr/bin "$B/w/bin"; ln -s usr/bin "$B/w/sbin"; ln -s usr/lib "$B/w/lib"; ln -s bin "$B/w/usr/sbin"
  for p in sh mount umount mountpoint mkdir grep pivot_root chroot modprobe cat tr sleep ls touch rm; do f=$(command -v $p || ls /usr/sbin/$p); cp -L "$f" "$B/w/usr/bin/$p"; ldd "$f" 2>/dev/null | grep -oE '/[^ ]+' ; done | sort -u | while read -r l; do mkdir -p "$B/w/usr/lib/$(dirname "${l#/lib/}")"; cp -L "$l" "$B/w/usr/lib/${l#/lib/}"; done
  cp "$Q" "$B/w/usr/bin/wii-schutz"; chmod 755 "$B/w/usr/bin/wii-schutz"
  printf '# Kommentar hier\nproc            /proc           proc    defaults          0       0\nPARTUUID=ab-01  /boot/firmware  vfat    defaults          0       2\nPARTUUID=ab-02  /               ext4    defaults,noatime  0       1\ntmpfs /tmp tmpfs nosuid 0 0\n' > "$B/w/etc/fstab"; echo alt > "$B/w/etc/wert"; : > "$B/w/etc/wii-schutz.an"; : > "$B/w/etc/wii-stick.bereich"
  printf '# x\r\nWLAN_NAME=\r\n\r\nWLAN_PASSWORT=\r\nGERAETE_PASSWORT=\r\n' > "$B/w/schutz-probe/wlan.txt"
  cat > "$B/w/usr/bin/init" <<'I'
#!/bin/sh
echo "INIT pid=$$ args=$*"; [ -e /run/wii-schutz.aktiv ] && echo AKTIV; echo neu > /etc/wert; echo x > /etc/dazu; rm -f /etc/wii-stick.bereich
echo "fstab: $(cat /etc/fstab)"; echo "wert: $(cat /etc/wert) fest: $(cat /media/fest/etc/wert)"; [ -e /proc/self/status ] && [ -c /dev/null ] && echo DEV-PROC-OK; ls /mnt | grep -c .
I
  chmod 755 "$B/w/usr/bin/init"; }
lauf() { : > "$B/w.konsole"; unshare -Urmpf --propagation private bash -c 'W=$1; mount --bind $W $W; mount -o remount,bind,ro $W 2>/dev/null; [ -z "$2" ] || mount -o remount,bind,rw $W; mount -t proc proc $W/proc; mount -t tmpfs run $W/run; mount -t tmpfs dev $W/dev; for n in null console kmsg; do : > $W/dev/$n; done; mount --bind /dev/null $W/dev/null; mount --bind $W.konsole $W/dev/console; mkdir -p $W/run/x; cd $W; mkdir -p $W/mnt 2>/dev/null; pivot_root . mnt; exec chroot . /bin/sh -c "umount -l /mnt; exec /usr/bin/wii-schutz einzel wort"' x "$B/w" "$1" 2>&1; cat "$B/w.konsole"; }
pruef() { if grep -qE "$2" <<< "$A"; then echo "  ok: $1"; else echo "  FEHLT: $1"; rc=1; fi; }
echo "== 1 Schutz an"; bau; A=$(lauf); echo "$A"; pruef aktiv '^AKTIV'; pruef "Argumente" 'args=einzel wort'; pruef pid1 'pid=1 '; pruef "Schreiben nur im RAM" 'wert: neu fest: alt'; pruef "dev und proc" DEV-PROC-OK; [ "$(cat "$B/w/etc/wert")" = alt ] && [ ! -e "$B/w/etc/dazu" ] && [ -e "$B/w/etc/wii-stick.bereich" ] && echo "  ok: Karte unveraendert" || { echo "  FEHLT: Karte unveraendert"; rc=1; }; grep -q '^fstab: proc /proc proc defaults 0 0' <<< "$A" && grep -q '^PARTUUID=ab-01 /boot/firmware vfat defaults,ro 0 0' <<< "$A" && grep -q '^tmpfs /tmp' <<< "$A" && ! grep -q 'ab-02' <<< "$A" || { echo "  FEHLT: fstab"; rc=1; }
fall() { echo "== $1"; A=$(lauf rw); pruef "$2" "$2"; if grep -q '^AKTIV' <<< "$A" || ! grep -q '^INIT pid=1' <<< "$A"; then echo "  FEHLT: normaler Start"; echo "$A"; rc=1; else echo "  ok: normaler Start"; fi; }
bau; rm "$B/w/etc/wii-schutz.an"; fall "2 ausgeschaltet" "nicht eingeschaltet"
bau; : > "$B/w/etc/wii-stick.neue-karte"; fall "3 neue Karte" "erster Start"
bau; rm "$B/w/etc/wii-stick.bereich"; fall "3b Karte alter Art" "nicht aufgeteilt"
bau; : > "$B/w/schutz-probe/kein-schutz.txt"; fall "6b Notausgang" "Notausgang"
bau; sed -i 's/ overlay -o/ gibtsnicht -o/' "$B/w/usr/bin/wii-schutz"; fall "7 overlay kaputt" "overlay geht nicht"
bau; sed -i 's/pivot_root \. mnt/false/' "$B/w/usr/bin/wii-schutz"; fall "8 pivot_root kaputt" "pivot_root"
[ $rc = 0 ] && echo SCHUTZ-PROBE-OK || echo SCHUTZ-PROBE-FEHLER
