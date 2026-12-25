# Roadmap: what is not done

Each item says what it is, what is proposed, and the effect on the code. None
is implemented; `docs/LANGUAGE-DIFFERENCES.md`, `docs/FFI.md` and
`docs/BUILDING.md` describe what exists. Every change to code generation is
made in both languages of the generator (`src/*.imc` and `stage0/gen_*.c`) and in both IR writers
(`src/ir2ll.imc`, `src/ir2llx.imc` and `tools/ir2ll.c`), and `tests/seed`
requires the seed and stage 2 to keep writing the same IR.

A call to C stays visibly different from a call to IMP, whose arguments are
by reference: `CCALL` is always written.

## Language

### 5. What is left of the original's channel I/O

Done 2026-12-17 (`OPEN`, `GETLCH`, `SETLCH`): `OPEN(CH,ARY)` is `INIT` with the mode, the device name and the addresses of the two headers (an array of two words, as 64 bit addresses do not fit the halves of one word) in an array; `GETLCH(0)` and `SETLCH(V)` are `tcgetattr`, `tcsetattr` and the window size of `ioctl` (the console functions on Windows) as a word: bit 0 terminal, 1 echo, 2 line mode, 3 signals, the columns in bits 8 to 23, the rows in 24 to 39: `tests/native/chanopen` (a file as input: 0 and -1), `tests/tty` (a pseudo-terminal of 30 by 100). The constants of the terminal in `tools/sysconst.sh` were read from the headers of the sysroots for powerpc64le and Cygwin (Cygwin's ECHO is 4 and its window request 21505, not Linux's; corrected 2026-12-18); mips, mipsel and mips64el were read from their sysroots too, and `tests/native` was run on all three under qemu's user mode (39 programs each, 2026-12-18: `imp-sysroot` has them from Debian 10 for mips, the last release with it, and Debian 12 for the others), sparc64 was read from the headers of Debian Ports but cannot be linked (lld stops at an unknown relocation, 82, in crti.o of its glibc), so sparc is left out of the table and of crunt; nothing was run on Cygwin.

Done 2026-12-17 (the tape): the device `MTA` (`MTA0` to `MTA7`, the tape drives of TOPS-10) is an archive of tar named by `IMPDEV_MTA0` (or `IMPDEV_MTA`); its files are the members; `lib/imptar.iml` reads V7, ustar, GNU (L, K, base 256) and pax (x; a global header g is passed over) and writes any of the four (`IMPTAPE_FORMAT`, else ustar, pax for a name that does not fit); `MTAPE` 0, 1, 3, 6, 7, 10B, 11B, 13B, 16B, 17B, 100B, 101B, 200B (all of the TOPS-10 table: rewind, end of file, skip and backspace a record or a file, end of tape, unload) on the archive, `tests/native/chanmt`; `tests/native/chantape` (round trip in each format, also on s390x and i386) and `tests/tape` (GNU tar or bsdtar reads what it writes and it reads what tar makes). The numbers of the functions of `MTAPE` are those of the table in the TOPS-10 to TOPS-20 System Programmer's Guide, chapter 10 (pdp-10.trailing-edge.com, `bb-x130a-sb/03/monitr.mem`).

Done 2026-12-17 (binary mode and devices): mode `14B` is binary mode (records of a count word, the words and a checksum word of 8 bytes, least significant byte first; the checksum is the count plus the words; `INPUT` gives -1 with `20000B` at the end and `40000B` for a bad record: `tests/native/chanbin`); the device `NUL` is the null file and any other device name is the environment variable `IMPDEV_NAME` (a directory if it ends with a slash, else a file or device); `tests/native/chandev`. Of channel I/O only what Unix has no meaning for (the date, protection and project-programmer words) is left out.

Done 2026-12-16 (the other calls): `IN`, `OUT` and `RELEA` (the manual's names), `GETCHA` (a channel not set up, 15 down, else -1) and `UGETF` (the first block not used, 1 for an empty file, from the size of the file); `tests/native/chanmore`.

Done 2026-12-16 (the ring of buffers): `INBUF(CH,N)` and `OUTBUF(CH,N)` before `LOOKUP`/`ENTER` give the channel N buffers of 1024 bytes (2 by default, as in the original); `INPUT` fills the next of the ring and `OUTPUT` writes the one filled and goes on, word 0 of the header always the buffer in use; `tests/native/ring`.

Done 2026-12-16 (the return values): INPUT and OUTPUT give 0 or -1; LOOKUP, ENTER and RENAME give 0 or -1 minus the TOPS-10 error number chosen from errno (`ERRNR` in `lib/impchan.iml`, `IMPERRNO` from `tools/sysconst.sh`); `tests/native/chanret`.

Done 2026-12-16: the terminal routines of the original (`INCHRW INCHRS INCHWL INCHSL SKPINC SKPINL RESCAN OUTCHR OUTSTR IONEOU CLRBFI CLRBFO`) are in the library (`lib/impcon.iml`; `IMPINWAIT` of the host file asks whether input is waiting: poll on Unix, the pipe, file and console calls on Windows), tested by `tests/native/console` on x86_64, s390x and i386 and under Wine (stdin as a file and as a pipe). The manual explains the channels and these routines in section 2.2.7. The rest below is what is still to do.

`INIT`, `LOOKUP`, `ENTER`, `INPUT`, `OUTPUT`, `CLOSE`, `RENAME` and `RELEAS` are in `lib/impchan.iml`: the monitor calls of TOPS-10 as routines over
`FILE *`, one buffer of 1024 bytes to a channel, a header of three words (the buffer, the byte pointer, the count). Added since: `USETI` and `USETO`
(an `fseek` to a block of 1024 bytes), the status of a channel (`GETSTS`, `SETSTS`, `STATZ`, `STATO`, with the bits of TOPS-10 for the end of the
file and a failed transfer), and dump mode (mode `17B`: `INPUT` and `OUTPUT` take a list of pairs, count and address, ended by a count of 0, and
move that many words of 8 bytes). `RLEAS` is back and the other `CORE` is in `free.imc`. The test is `tests/native/chan.imp` and `chan2.imp`.

Not provided (the rest is done, above): the date, protection and project-programmer words of `LOOKUP`, `ENTER` and `RENAME` (a Unix file has none of them that a program could set).
None of the tape's own programs uses it.

Decided (2026-11-11): the rest as far as a program of the tape needs it; the programs of the tape (the compiler's modules) need none of what is
not provided, so it stays so until a program that does is found.

### 11. The compiler on Windows

The runtime library for Windows and the programs it links run (`docs/BUILDING.md`, `tests/winrun`, under Wine), and so does **the seed**, the C compiler of the bootstrap: `tools/win-seed.sh` cross-builds `build/win-seed/impstage0.exe` from Linux (clang, MSYS2's ucrt64 LLVM, lld and libraries), with LLVM and lld in its process and `stage0/imphost-win.c` as its host layer, and under Wine it compiles and links the 38 programs of `tests/winrun` itself (`WINRUN_SEED=1`), which then print their goldens. **The compiler written in IMP runs there too, under Wine**: `tools/win-imp.sh` cross-builds `build/win-imp/impstage-llvm-ir.exe` from Linux (the modules compiled to COFF by the Linux compiler, their symbols renamed by `tools/imprename`, which reads and writes COFF now, linked with `libimp.a` for the UCRT, whose host layer is `lib/imphost-win.iml`: the temporary directory, `CreateProcess`, the program's own path, memory streams on temporary files), and under Wine it compiles and links, with lld in its process, the 38 programs of `tests/winrun` (`WINRUN_WINIMP=1`), the object of hello.imp being the seed's byte for byte. Not done: the images (`/U`, `/V`: COFF has no section the linker bounds, so no table of the compiler's variables), the compiler building itself on Windows, 32-bit and ARM, and a real Windows machine. (What was missing before: `lib/imphost.iml` forks, execs and waits (the
driver starts lld and the children of a compilation of several files), the temporary files of `src/driver.imc` are POSIX, and the images need the table of the compiler's variables that COFF has no
section for. Decided (2026-11-05): Windows is supported where LLVM and mingw can do it; what remains is `CreateProcess` and `WaitForSingleObject` where the host layer forks, a Windows
temporary directory, a table of the variables for COFF, and a run on a Windows machine, where Wine runs the programs and not yet the compiler's own build.

Cygwin: the runtime library is built for it and `imp-sysroot` fetches its packages, but the link stops at `__data_start__`, `__data_end__`, `__bss_start__` and `__bss_end__`, which GNU ld's script defines and lld does not (`docs/BUILDING.md`); nothing was run on Cygwin.

*Effect on the code.* A `lib/imphostx` for Windows and the link tables in `src/driver.imc` where a run shows them wrong.

## Tape routines: settled (2026-12-17)

`docs/porting/tape-names.md` compares the routine names of the tape with the port's. `RLEAS(CH)` is back (it calls `RELEAS`, the close of a channel, `src/impm.imc`). The monitor call `CORE(N)` of `impm` stays out: the manual of the tape does not describe it (it is the compiler's own call to the monitor), the arena is reserved once, `free.imc` has the tape's other `CORE(K)` that makes it usable (`IMPCORESET`), and a program of the tape needs nothing more; a routine here is real or absent, so it is absent.
