# Handoff: Windows 10, Cygwin, and Open Audit Work

Updated 2026-12-25 at `0407abe` (`main`; every CI group green at that commit: Linux amd64 and arm64, the Debian package,
macOS arm64, FreeBSD, NetBSD, OpenBSD, and Alpine on eight architectures). What was run and what was only read is stated
for each item; nothing here is guessed without saying so.

## Where things are

Everything marked "Wine" was run under **Wine 10.0 on Debian x86_64** and nowhere else. **Nothing has run on a real
Windows machine yet: that is the first Windows job.**

| Thing | State |
|---|---|
| Programs **for** Windows, msvcrt (`--target=x86_64-w64-mingw32`) | 40 programs of `tests/native` and the oracle compile, link and print the goldens (Wine; `tests/winrun`, in `make check`) |
| Programs for Windows, **UCRT** (`--target=x86_64-w64-mingw32-ucrt`) | the same 40 programs (Wine; `WINRUN_UCRT=1`, in `make check`); they import `api-ms-win-crt-*` and kernel32 only |
| The **seed** (stage0, C) built for Windows | `sh tools/win-seed.sh` cross-builds `build/win-seed/impstage0.exe`; under Wine it compiles and links, with lld in its own process, the 40 programs (`WINRUN_SEED=1`) |
| The **compiler written in IMP** built for Windows | `sh tools/win-imp.sh` cross-builds `build/win-imp/impstage-llvm-ir.exe`; under Wine it compiles and links the 40 programs (`WINRUN_WINIMP=1`), and its object of `hello.imp` is the seed's byte for byte |
| Channel I/O (ROADMAP item 5) | Done (2026-12-16/17): console routines (`lib/impcon.iml`), TOPS-10 return codes, ring buffers (`INBUF`/`OUTBUF`), `IN`/`OUT`/`RELEA`/`GETCHA`/`UGETF`, binary mode `14B`, `NUL`/`IMPDEV_*` devices, `MTA` tar tape (`lib/imptar.iml`, V7/ustar/GNU/pax) with full TOPS-10 `MTAPE` table (`d1c4b81`), `OPEN`/`GETLCH`/`SETLCH`, and `RLEAS` restored (`2700585`). Only date/protection/PPN words and optional-argument defaults are omitted |
| MIPS sysroots (`mips`, `mipsel`, `mips64el`) | Added (`tools/sysroots.tsv`, `crunt` `sysroots` `c89764aa`), 39 programs of `tests/native` pass each under QEMU user mode (2026-12-18). `tests/crossrun` and `tests/tty` do not yet have MIPS entries |
| SPARC64 | Blocked: LLVM has codegen, but `ld.lld` stops at relocation 82 (`R_SPARC_GOTDATA_OP`) in glibc `crti.o`; left out of `tools/sysroots.tsv` and `crunt` |
| Images (`/U`, `/V`) on Windows | Not possible yet: COFF has no table of the compiler's variables (`lib/impvarsx-coff.iml`) |
| The compiler building **itself** on Windows | Not tried |
| 32-bit Windows (`i686-w64-mingw32`, msvcrt) | Sysroot fetched and `hello.exe` links; never run |
| ARM Windows, i686 UCRT | Not done (MSYS2 `clangarm64` uses compiler-rt, not libgcc; MSYS2 dropped 32-bit) |
| Programs for **Cygwin** (`x86_64-pc-cygwin`) | Runtime library builds; link stops at `__data_start__`, `__data_end__`, `__bss_start__`, `__bss_end__`; terminal constants checked against Cygwin sysroot headers (`a481fee`), other `tools/sysconst.sh` Cygwin constants still from memory; nothing ever run on Cygwin |
| The compiler on **Cygwin** | Not tried |

The one command that makes a Windows program from Linux: `imp --target=x86_64-w64-mingw32-ucrt -o prog.exe prog.imp`.
It asks `tools/imp-sysroot` for the mingw-w64 files (fetched once from the `sysroots` branch of
<https://github.com/moebiusV/crunt>: `windows-ucrt/x86_64` from MSYS2's ucrt64 packages, `windows/x86_64` from Debian's
mingw-w64) and builds `libimp.a` for the target (`tools/mkrt.sh`). `docs/BUILDING.md` has the details,
`docs/sysroot.1` is the tool's manual page, and the README of `crunt` has the provenance and license of every directory.

## How the Windows builds are made (all from Linux; nothing is installed)

| Script | Makes | Needs |
|---|---|---|
| `tools/msys2-fetch.sh DIR NAME...` | unpacks MSYS2 ucrt64 packages into `DIR/ucrt64`, each checked against the SHA-256 of the repository database | curl or wget, zstd, tar, sha256sum |
| `tools/win-seed.sh` | `build/win-seed/impstage0.exe` (about 158 MB: LLVM 23 and lld are in it, every target) + `libxml2-16.dll libz-1.dll libzstd.dll libiconv-2.dll` beside it | clang and `ld.lld` of the host LLVM, the MSYS2 tree (fetched into `tmp/msys/w`, about 1.1 GB unpacked, by the script) |
| `tools/win-imp.sh` | `build/win-imp/impstage-llvm-ir.exe` + the same four DLLs + `build/win-imp/rt/libimp.a` (the runtime for the UCRT) | the above, and `make` done first (`build/llvm-ir2/impstage-llvm-ir` and `build/llvm-ir2/imprename`) |
| `tools/wine-setup.sh` | Wine 10.0 from Debian packages into `tmp/win` (`tmp/win/run.sh PROGRAM.EXE` runs one; `TMPDIR` must not be set) | apt-get download, dpkg-deb, unshare |

Two Wine details learned the hard way: Wine's `user32.dll` needs `zlib1.dll` in the prefix's `system32`;
and a program run under Wine sees host paths as `Z:/...` (a path starting with `/` works too).

**The seed and the IMP compiler for Windows find their parts like this**: the syntax files by the environment
(`IMPSYNTAX`, `IMPFFI`; `lib/utf8.imc` is beside `IMPFFI`), the runtime library by `IMPLIB`, and mingw-w64's files by
`IMPSYSROOT` or the directory above the one the program is in (the tree of MSYS2's ucrt64 has `bin/`, `lib/`, `include/`:
the start file `lib/crt2.o`, `libmingw32.a`, `libucrt.a`, libgcc). The UCRT is linked unless `IMPCRT=msvcrt`.

## Open audit fixes (2026-12-25)

Fix these before adding new features:

### P0 — False-green test and build scripts
1. `tools/win-seed.sh:39-44`: `ld.lld ... 2>&1 | head -40 || true` swallows linker failures; write to `$out/link.log` and exit non-zero on error (matching `tools/win-imp.sh`).
2. `tests/sysroot/run.sh:22-26`: empty stdout from `hello.exe` under Wine is silently skipped; probe Wine health separately and check exit status.
3. `tests/winrun/run.sh:19-37, 60-66`: when `IMP_TEST_NET=1`, failures in `win-seed.sh`, `win-imp.sh`, or `imp-sysroot` degrade to `exit 77`; Wine compiler and binary exit codes are ignored. Check binary exit codes in `tests/crossrun/run.sh:48-54`, `tests/runtime/run.sh:22`, and `tests/direct/run.sh:23` as well.
4. `tests/decls/run.sh:34-35`: second `$w -Sir` exit status is unchecked; assert exit `0`, `[ -s $out/without.ll ]`, and `grep -Eq 'declare i(32|64) @"strcmp"\(\.\.\.\)'`.
5. `tests/image/run.sh:48, 54`: remove hardcoded `grep -v -e ':_25'` (identify the saved arena pointer and relocate it or add it to `IMGSKIP`); fail if `IMPCOREBASE` relocation is not exercised.
6. `tests/direct/ir2ll.sh:32`: separate `command -v python3` from running `tools/ir2ll-fuzz.py` so fuzzer failures fail the test.
7. `tests/tape/run.sh:7,20,23,34,35` and `tests/tty/run.sh:7,17,23,35`: missing deps exit `0` instead of `77`; subprocess exit statuses are unchecked.
8. `.github/workflows/ci-linux.yml:69`: `debian-package` job tests `impstage0` instead of the installed `imp` binary.

### P1 — Verified code bugs
1. `lib/imptar.iml:264-265`: `TAH` is `520 LONG` (4,160 bytes), but PAX with `L=4095` rounds `D` to 4,608 bytes — a 448-byte buffer over-read in `fwrite`. Enlarge `TAH` or bound `L`.
2. `lib/imptar.iml:200`: undeclared `CCALL time(0) AND 4294967295` instead of `IMPTIME(0)` (wrong NetBSD symbol and Y2038 mask).
3. `lib/imptar.iml:120`: `TSG: PO:=E; GO TO TS0;` silently skips global PAX (`g`) headers despite comments/docs.
4. `lib/imptar.iml:173`: `TARB(LOC(TAN),(CCALL strlen(LOC(TAN)))-1)=47` reads `TAN[-1]` on an empty filename.
5. `lib/imphost-win.iml:160`: undeclared `I:=0;` inside `IMPEXEPATH`.
6. `lib/imphost-win.iml:202`: passes 1-arg IMP `SUBR` `LOC(TDCLEAN)` directly to `CCALL atexit(...)` instead of a `CALLBACK VOID` wrapper.
7. `lib/imphost-win.iml:234-245`: `QCPY` lacks a bounds check on `CMDB` and trailing-backslash escaping before closing `"`.
8. `stage0/imphost-win.c:184-212`: `imptmpbase()` writes `td_dflt`, which `td_make()` never reads.

Also remove the dummy CI-trigger comment at `Makefile:1` and update `tools/guard.sh` to exclude reusable `tmp/{win,msys,qemu-user}` asset dirs alongside `tmp/vm`.

## On the Windows 10 machine, in order

Copy these from the Linux build (`build/win-seed/` and `build/win-imp/` are enough to run without rebuilding, and
`tmp/msys/w/ucrt64` is the MSYS2 tree with `include/`, `lib/`, `bin/`):

1. **Copy**: `build/win-seed/{impstage0.exe,*.dll}`, `build/win-imp/{impstage-llvm-ir.exe,*.dll,rt/libimp.a}`,
   `src/syntax.imc`, `lib/ffi.imc`, `lib/utf8.imc`, `tests/native/`, `tests/oracle/`, `tests/golden/`, and the
   `windows-ucrt/x86_64` sysroot (or `tmp/msys/w/ucrt64`).
2. **Programs first**: run a `hello.exe` compiled on Linux with `--target=x86_64-w64-mingw32-ucrt` (and one with
   msvcrt). Confirm it runs on real Windows 10 with no missing DLLs.
3. **The seed**: set `IMPSYNTAX`, `IMPFFI`, `IMPLIB`, `IMPSYSROOT`, and run `impstage0.exe -o hello.exe tests/native/hello.imp`,
   then run `hello.exe`.
4. **The IMP compiler**: same with `impstage-llvm-ir.exe`. Compile a multi-file program (`impstage-llvm-ir.exe -o m.exe a.imp b.imp`)
   to exercise `IMPRUNKID` in `lib/imphost-win.iml` (written, never run).
5. **What Wine may have hidden**: real Windows console `GETLCH`/`SETLCH` (`IMPLCGET`/`IMPLCSET`), `MTA` tar tape on
   Windows (`chantape`/`chanmt` are skipped in `tests/winrun` because Windows libc lacks `setenv`), file-locking and
   backslash path handling, `atexit(TDCLEAN)`, and `TMP`/`TEMP` cleanup.
6. **Left to build**:
   - COFF variables table for `/U` and `/V` images (`lib/impvarsx-coff.iml`).
   - Self-hosting on Windows (`impstage-llvm-ir.exe` building stage 2 on Windows).
   - 32-bit Windows (`i686-w64-mingw32`) test run and ARM64 Windows (`clangarm64`, `libclang_rt.builtins`).
   - Test coverage: add channel/string tests and multi-file test to `tests/winrun/run.sh`; add channel/string tests and
     MIPS entries to `tests/crossrun/run.sh`; split heavy Wine/QEMU runs out of default `make check`.

## Cygwin

Two jobs:
1. Supply or replace the four GNU ld linker-script symbols (`__data_start__`, `__data_end__`, `__bss_start__`,
   `__bss_end__`) where `ld.lld` stops when linking for `x86_64-pc-cygwin`.
2. Verify the `cygwin` values in `tools/sysconst.sh` (`mmap`, `dirent`, `_reent`) on a real Cygwin host (terminal
   constants were checked against sysroot headers in `a481fee`; the rest are from memory).

## Facts a new session needs

- **Repos:** `moebiusV/imp72`, `moebiusV/crunt` (`main` is docs/LICENSES/Pages site; `sysroots` branch holds
  `linux/debian10`, `linux/debian12`, `linux/debian13`, `linux/alpine322`, `windows`, `windows-ucrt`, `freebsd`,
  `openbsd`, `netbsd`; macOS is excluded because `libSystem.tbd` has no standalone license and is fetched from Zig).
- **CI:** GitHub Actions; tag a commit message with `[ci:linux]`, `[ci:alpine]`, `[ci:bsd]`, or `[ci:macos]` to run
  one group. Pushing cancels previous runs; docs-only pushes run no CI. Check-run annotations are public at
  `https://api.github.com/repos/moebiusV/imp72/check-runs/ID/annotations`.
- **Reproduce an Alpine architecture locally:** `CI_CPUSET=0-3 sh tools/ci-arch.sh ppc64le build` then `check`
  (Docker + QEMU binfmt; work stays in `tmp/ci-ppc64le/tree`, owned by root — remove with a container).
- **Disk guard:** `tools/guard.sh` kills builds silently (`exit 137`) when `build/` + `tmp/` (excluding `tmp/vm`)
  exceed 10 GB. Because `tmp/` holds reusable assets (`win`, `msys`, `qemu-user`), run `sh tools/guard.sh -g 30 make`.
- **Working rules:** scratch only in repo-local `tmp/` (never `/tmp`); one container and one VM at a time; check
  `git status` before `git add -A`; push only when told; do not include assistant attribution lines in commit messages
  (`.git/hooks/commit-msg` rejects them).
- **IMP traps:** arithmetic evaluates right to left (`B-1+8` is `B-(1+8)`); constant offsets in `[B+8]` are words
  while variable offsets are bytes; `PRINT` argument evaluation order is not left to right; an unclosed `#` comment
  swallows the rest of the file; an apostrophe in a comment can end it; a conditional without `ELSE` is a statement,
  not a boolean; library modules cannot call `IMPBYTE`; files end with `%%` with no trailing `;` before it; `INIT`
  writes into its header arguments.
- **CI lessons:** LLVM 23 has no `default<Os>`; the seed C must be 64-bit clean on 32-bit hosts; short-string words
  are in memory order (first byte is the high byte on big-endian); `impcallp` returns a C `long` (high half on 32-bit
  big-endian — use `impcallw` for IMP routines).
