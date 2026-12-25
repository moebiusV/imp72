#!/bin/sh
# The tape device MTA reads and writes the archives of tar, and tar does too: tests/tape/wtape.imp writes three members (ONE.TXT, a name of 120
# bytes with no slash, a name of 130 bytes with a slash at 40) in the format IMPTAPE_FORMAT, and tar must list and extract them; tar makes
# the same three files in each of its formats and tests/tape/rtape.imp reads them.  Skipped if there is no tar.  Run from the top of the tree.
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root" || exit 1
command -v tar >/dev/null 2>&1 || { echo "skipped: no tar"; exit 77; }
driver=${DRIVER:-stage0/impstage0}
out=build/tape
rm -rf $out; mkdir -p $out
fail=0
bad() { echo "FAILED: $1" >&2; fail=1; }
$driver -o $out/wtape tests/tape/wtape.imp > $out/wtape.log 2>&1 || { cat $out/wtape.log; bad "wtape did not compile"; exit 1; }
$driver -o $out/rtape tests/tape/rtape.imp > $out/rtape.log 2>&1 || { cat $out/rtape.log; bad "rtape did not compile"; exit 1; }
bsd=0; tar --version 2>/dev/null | grep -qi bsdtar && bsd=1
a=$(printf 'A%.0s' $(seq 120)); b1=$(printf 'B%.0s' $(seq 40)); b2=$(printf 'B%.0s' $(seq 89))
for f in v7 ustar gnu pax auto; do
    echo "== tape $f (written by imp)"
    rm -f $out/w-$f.tar
    ( cd $out && IMPDEV_MTA0=w-$f.tar IMPTAPE_FORMAT=$f ./wtape > w-$f.log 2>&1 ) || bad "$f: wtape: exit status $?"
    tar tf $out/w-$f.tar >$out/w-$f.list 2>$out/w-$f.err || bad "$f: tar tf: $(head -3 $out/w-$f.err)"
    lens=$(awk '{printf "%d ",length}' $out/w-$f.list)
    rm -rf $out/x; mkdir $out/x                                       # (extract to files: not every tar has xOf)
    ( cd $out/x && tar xf ../w-$f.tar >../x-$f.log 2>&1 ) || bad "$f: tar xf: $(head -3 $out/x-$f.log)"
    body=$(for n in ONE.TXT $a $b1/$b2; do [ -f "$out/x/$n" ] && cat "$out/x/$n"; done | tr -d '\n')
    case $f in v7) want_l="7 " want_b=HELLO ;; ustar) want_l="7 130 " want_b=HELLOSLASH ;; *) want_l="7 120 130 " want_b=HELLOWORLD!SLASH ;; esac
    [ "$lens" = "$want_l" ] || bad "$f: tar lists names of $lens, not $want_l"
    [ "$body" = "$want_b" ] || bad "$f: tar extracts $body, not $want_b"
    [ "$f" = auto ] && continue
    echo "== tape $f (written by tar)"
    case $f in v7) tf=v7; [ $bsd = 1 ] && tf=v7tar ;; gnu) tf=gnu; [ $bsd = 1 ] && tf=gnutar ;; *) tf=$f ;; esac
    rm -rf $out/src; mkdir -p $out/src/$b1
    printf HELLO > $out/src/ONE.TXT; printf 'WORLD!' > $out/src/$a; printf SLASH > $out/src/$b1/$b2
    ( cd $out/src && tar --format=$tf -cf ../t-$f.tar ONE.TXT $a $b1 >/dev/null 2>&1 || tar -cf ../t-$f.tar --format $tf ONE.TXT $a $b1 >/dev/null 2>&1 )
    [ -s $out/t-$f.tar ] || { echo "skipped: this tar makes no $f"; continue; }
    IMPDEV_MTA0=$out/t-$f.tar $out/rtape > $out/r-$f.got 2>&1 || bad "$f: rtape: exit status $?"
    case $f in
        v7) want="  MEMBER 1 BYTES 5|  ONE 0 5|  LONG -1 0|  SLASH -1 0" ;;
        ustar) want="  MEMBER 1 BYTES 5|  MEMBER 2 BYTES 5|  ONE 0 5|  LONG -1 0|  SLASH 0 5" ;;
        *) want="  MEMBER 1 BYTES 5|  MEMBER 2 BYTES 6|  MEMBER 3 BYTES 5|  ONE 0 5|  LONG 0 6|  SLASH 0 5" ;;
    esac
    got=$(tr '\n' '|' < $out/r-$f.got | sed 's/|$//')
    [ "$got" = "$want" ] || bad "$f: imp reads what tar made as $got, not $want"
done
$driver -o $out/long tests/tape/long.imp > $out/long.log 2>&1 || { cat $out/long.log; bad "long did not compile"; exit 1; }
# (not every tar takes a name that long: BusyBox's and OpenBSD's refuse the archive; GNU tar and bsdtar list it)
longtar=0; tar --version 2>/dev/null | grep -qiE 'GNU tar|bsdtar' && longtar=1
for f in pax gnu; do
    echo "== tape $f (a name of 4095 bytes, written and read by imp)"
    ( cd $out && IMPDEV_MTA0=l-$f.tar IMPTAPE_FORMAT=$f ./long > l-$f.got 2>&1 ) || bad "$f: long: exit status $?"
    got=$(tr '\n' '|' < $out/l-$f.got)
    [ "$got" = "ENTER 0|CLOSE 0|BY NAME 0|BYTES 5|" ] || bad "$f: a name of 4095 bytes: imp reads back $got"
    if [ $longtar = 1 ]; then [ "$(tar tf $out/l-$f.tar | awk '{print length}')" = 4095 ] || bad "$f: tar does not list a name of 4095 bytes"
    else echo "skipped: this tar is not asked to list a name of 4095 bytes"; fi
done
# (the extended header of that name is 9 blocks: what follows its records is zeros, from the byte 4160 of its data, which starts at 512)
[ "$(dd if=$out/l-pax.tar bs=1 skip=4672 count=448 2>/dev/null | tr -d '\0' | wc -c)" -eq 0 ] || bad "pax: the padding of the extended header is not zeros"
echo "== tape v7 directory (a regular entry whose name ends with a slash, as bsdtar writes in v7)"
IMPDEV_MTA0=tests/tape/v7dir.tar $out/rtape > $out/v7dir.got 2>&1 || bad "v7 directory: rtape: exit status $?"
got=$(head -2 $out/v7dir.got | tr '\n' '|')
[ "$got" = "  MEMBER 1 BYTES 5|  ONE 0 5|" ] || bad "v7 directory: imp reads $got"
echo "== tape pax global header (as git archive and GNU tar write it: it is passed over)"
IMPDEV_MTA0=tests/tape/global.tar $out/rtape > $out/global.got 2>&1 || bad "global header: rtape: exit status $?"
got=$(head -2 $out/global.got | tr '\n' '|')
[ "$got" = "  MEMBER 1 BYTES 5|  ONE 0 5|" ] || bad "global header: imp reads $got"
[ $fail = 0 ] && echo ok
exit $fail
