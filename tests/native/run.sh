#!/bin/sh
# Native tests: each tests/native/NAME.imp is compiled by impstage0, linked with
# NAME_main.c, run, and its output compared with NAME.out.  Run from the top
# of the repository (make check does).
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root" || exit 1
driver=${DRIVER:-stage0/impstage0}              # DRIVER=build/direct/impstage-llvm-ir with IMPSYNTAX=src/syntax.imc: the code generator of src/llvm-ir
out=${NATIVE_OUT:-build/native}
lib=${NATIVE_LIB:-build/lib/libimp.a}          # NATIVE_LIB=build/lib/libimp.a for the code generator of src/llvm-ir
mkdir -p $out
fail=0
for p in tests/native/*.imp; do
    n=$(basename "$p" .imp)
    echo "== native $n"
    p=$(sh tools/nativesrc.sh "$p" $out)              # (OpenBSD: srand_deterministic)
    # printf's %ld takes 32 bits where the word is 64: ffi2 only holds with a 64 bit long
    if [ "$n" = ffi2 ] && [ "$(sh tools/longbits.sh)" != 64 ]; then echo "skipped: long is not 64 bits"; continue; fi
    if [ -f tests/native/${n}_main.c ]; then
        $driver -c -o $out/$n.o "$p" \
            || { echo "FAILED: $n: impstage0" >&2; fail=1; continue; }
        cc $(sh tools/nopie.sh) -Ilib $NATIVE_CFLAGS -o $out/$n tests/native/${n}_main.c $out/$n.o \
            $lib || { echo "FAILED: $n: link" >&2; fail=1; continue; }
    else
        $driver -o $out/$n "$p" \
            || { echo "FAILED: $n: impstage0" >&2; fail=1; continue; }
    fi
    inf=/dev/null; [ -f tests/native/$n.in ] && inf=tests/native/$n.in           # (the input of the program: none, else NAME.in)
    $out/$n <$inf >$out/$n.got || { echo "FAILED: $n: run" >&2; fail=1; continue; }
    rm -f IOTEST.TMP
    cmp -s $out/$n.got tests/native/$n.out \
        || { diff $out/$n.got tests/native/$n.out; echo "FAILED: $n: output" >&2; fail=1; continue; }
    echo ok
done
exit $fail
