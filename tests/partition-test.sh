#!/bin/bash
# Prueft die Partitionsrechnung an kuenstlichen Kartendateien, ohne root und ohne die echte Karte
S=$(realpath "${1:?Aufruf: bash partition-test.sh ../pi/wii-stick.sh}"); export PATH=/tmp/tp/stub:/usr/sbin:/usr/bin:/sbin:/bin LC_ALL=C; B=/tmp/tp/w; rm -rf $B; mkdir -p $B /tmp/tp/stub; cd $B; rc=0
for c in partx resize2fs; do printf '#!/bin/sh\necho "STUB '$c' $*"\n' > ../stub/$c; done
printf '#!/bin/sh\necho $(( $(stat -c %%s "$2") / 512 ))\n' > ../stub/blockdev; chmod 755 ../stub/*
lauf() { # Name, Layout, Wurzelnummer
 K=$B/$1/mmcblk0; mkdir -p $B/$1/root/etc; truncate -s 30G $K; printf "$2" | sfdisk -q $K; echo 12582912 > $B/$1/root/etc/wii-stick.bereich
 # vorhandener Wii-Bereich: Tabelle mit FAT-Partition und Kennung
 L=$(( (62914560-8192-12582912)/2048*2048 )); truncate -s $((L*512)) $B/$1/b; printf "label: dos\nstart=2048, size=$((L-2048)), type=c\n" | sfdisk -q $B/$1/b
 dd if=$B/$1/b of=$K bs=512 count=1 seek=12582912 conv=notrunc status=none; printf WIISTICK-BEREICH | dd of=$K bs=512 seek=$((12582912+62)) conv=notrunc status=none
 echo "== $1"; sfdisk -d $K | grep -E 'label-id|p[0-9]'; unshare -Ur bash "$S" einteilen $K ${K}p$3 $B/$1/root || rc=1; echo "-- danach"; sfdisk -d $K | grep -E 'label-id|p[0-9]' | tee $B/$1/n
 grep -qE "p$3 : start= *$4, size= *$((12582912-$4))," $B/$1/n && grep -qE "p3 : start= *12584960, size= *$((L-2048)), type=c" $B/$1/n || { echo FEHLT; rc=1; }; }
lauf raspberry 'label: dos\nlabel-id: 0x1234abcd\nstart=16384, size=1048576, type=c\nstart=1064960, size=4702208, type=83\n' 2 1064960
grep -qE 'p1 : start= *16384, size= *1048576, type=c' $B/raspberry/n && grep -q 0x1234abcd $B/raspberry/n || { echo "FEHLT p1"; rc=1; }
lauf orangepi 'label: dos\nlabel-id: 0x99\nstart=8192, size=3000000, type=83\n' 1 8192
rm -rf $B; [ $rc = 0 ] && echo TEIL-PROBE-OK || echo TEIL-PROBE-FEHLER
