/*
 * imps0.c -- the stage 0 driver.  The part of decus/impm.imc that matters
 * here: read the bootstrap syntax with RSYN, then compile the rest of the
 * file, and any other files named, with the syntax built so far.
 *
 *     imps0 [-s LETTERS] [-o FILE] [-c IRFILE] [-T TARGET] SYNTAX [FILE ...]
 *
 * -s sets compiler switches, each letter of LETTERS the switch of that name
 * (the original's /A /B ... on the command line); the ones that mean
 * something here are G (trace the parser), I (print the directory), N (print
 * the connectivity matrices with the graph), P (trace semantics execution),
 * M (trace tree matching), S (print the semantics array), T (print the code
 * tree), X (print the syntax graph), L (list the source), Z (statistics).
 * Dumps go to the file given with -o, else to standard output.  -c writes
 * the IR of the program to a file (- is standard output); LLVM turns it into
 * the object.  -T names the machine the IR is lowered for (amd64, the default,
 * or aarch64): the registers of the procedure call standard.
 *
 * The same program is also the compiler, impstage0 (a link to it, or a
 * copy: the name decides):
 *
 *     impstage0 [-S | -c] [-o OUT] [-s LETTERS] [-C SYNTAX] FILE.imp ...
 *
 * It reads the syntax of the language (src/syntax.imc) and the extension ffi.imc,
 * compiles the files with the kernel above to IR, and makes the IR, with LLVM
 * in this process, into an executable (default), an object (-c), LLVM IR (-S)
 * or assembly or IR text.  It finds its parts relative to
 * itself: in the source tree (stage0/impstage0, src/, lib/, build/) or installed
 * (PREFIX/bin/impstage0, PREFIX/lib/imp/, PREFIX/share/imp/).
 */
/* the compiler driver below uses POSIX (readlink, realpath, mkdtemp) */
#define _XOPEN_SOURCE 700
#ifdef __APPLE__
#define _DARWIN_C_SOURCE        /* macOS hides mkdtemp under _XOPEN_SOURCE alone */
#endif
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "imp.h"
#include "ir.h"
#include "gen.h"
#ifdef _WIN32
#include <windows.h>
#include "winport.h"
#define realpath(p, b) _fullpath((b), (p), PATH_MAX)
#endif


/* the LLVM back end in the process (stage0/llvm.c); llvmhave tells whether the compiler was built with the LLVM libraries */
extern long llvmhave(long), llvmobj(const char *ir, size_t n, const char *out), llvmobjmem(const char *ir, size_t n, char **obj, size_t *objn),
    llvmsave(const char *ir, size_t n, const char *out), llvmasm(const char *ir, size_t n, const char *out);
/* the temporary files (stage0/imphost.c): none unless the link needs a file for the object */
extern long imptmpbase(const char *dflt), imptmpobj(const char *buf, size_t n, char *out);
static FILE *kernel_ir;                         /* the driver: where the kernel writes the IR text (a memory stream), else the file of -c */

static void
cotree_hook(word k)
{
    cotree(k);
}

static void
usage(void)
{
    fputs("usage: imps0 [-s LETTERS] [-o FILE] [-c IRFILE] [-T TARGET] SYNTAX [-H DECLARATIONS | FILE] ...\n", stderr);
    exit(2);
}

static int
kernel_main(int argc, char **argv)
{
    int i = 1, nfiles;
    const char *out = NULL, *irout = NULL;
    char **files;

    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            const char *p;

            for (p = argv[++i]; *p; p++)
                if (isalpha((unsigned char)*p))
                    finam5 |= (word)1 << (toupper((unsigned char)*p) - 'A');
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc)
            irout = argv[++i];
        else if (strcmp(argv[i], "-T") == 0 && i + 1 < argc) {
            if (!ir_settarget(argv[++i])) {
                fprintf(stderr, "imps0: no target %s\n", argv[i]);
                return 2;
            }
        } else
            usage();
        i++;
    }
    if (argc - i < 1)
        usage();
    files = argv + i;
    nfiles = argc - i;
    if (out != NULL && (listing = fopen(out, "w")) == NULL) {
        perror(out);
        return 1;
    }

    if (irout == NULL && kernel_ir != NULL)
        ir_open(kernel_ir);
    if (irout != NULL) {
        FILE *f = strcmp(irout, "-") == 0 ? stdout : fopen(irout, "w");

        if (f == NULL) {
            perror(irout);
            return 1;
        }
        ir_open(f);
    }
    gen_init();
    if (lexin(files[0]) != 0) {
        fprintf(stderr, "CAN'T FIND FILE: %s\n", files[0]);
        return 1;
    }
    rsyn();
    imp_msg("SYNTAX BOOTSTRAPPED");

    for (i = 0; i < nfiles; i++) {
        if (i > 0 && strcmp(files[i], "-H") == 0 && i + 1 < nfiles) {       /* a file of declarations for each source from here on */
            lexhdr(files[++i]);
            continue;
        }
        if (i > 0 && lexin(files[i]) != 0) {
            fprintf(stderr, "? FILE NOT FOUND: %s\n", files[i]);
            return 1;
        }
        stinit();
        cotree(0);
        parse_cotree = cotree_hook;
        parse("#PG");
        ckdone();
        if (finam5 & SW_TTYLIST)
            pstats();
        if (finam5 & SW_GPRINT)
            gprint();
        if (finam5 & SW_TPRINT)
            tprint();
        if (finam5 & SW_SEMPER)
            semper();
        if (finam5 & SW_DSPILL)
            dstats();
    }
    if (listing != NULL)
        fclose(listing);
    return (finam5 & SW_ERRORS) ? 1 : 0;
}


/* ---- the compiler: the kernel, then a back end ----------------------------- */

static int
exists(const char *path)
{
    return access(path, X_OK) == 0 || access(path, R_OK) == 0;
}

/* the directory of the running program */
static int
exe_dir(const char *argv0, char *dir, size_t n)
{
    char buf[PATH_MAX], *slash;
#ifdef _WIN32
    ssize_t k = winexepath(buf, sizeof buf) == 0 ? (ssize_t)strlen(buf) : -1;       /* Windows has no /proc/self/exe */
#else
    ssize_t k = readlink("/proc/self/exe", buf, sizeof buf - 1);
#endif

    if (k > 0)
        buf[k] = '\0';
    else if (strchr(argv0, '/') != NULL) {
        if (realpath(argv0, buf) == NULL)
            return -1;
    } else {                            /* found through PATH */
        const char *p = getenv("PATH");
        char cand[PATH_MAX];

        buf[0] = '\0';
        while (p != NULL && *p) {
            const char *e = strchr(p, ':');
            size_t len = e ? (size_t)(e - p) : strlen(p);

            snprintf(cand, sizeof cand, "%.*s/%s", (int)len, p, argv0);
            if (access(cand, X_OK) == 0 && realpath(cand, buf) != NULL)
                break;
            buf[0] = '\0';
            p = e ? e + 1 : NULL;
        }
        if (buf[0] == '\0')
            return -1;
    }
    slash = strrchr(buf, '/');
    if (slash == NULL)
        return -1;
    *slash = '\0';
    snprintf(dir, n, "%s", buf);
    return 0;
}

/* replace a path by the environment variable's value, if it is set */
static void
override(char *path, size_t n, const char *name)
{
    const char *v = getenv(name);

    if (v != NULL && *v)
        snprintf(path, n, "%s", v);
}

/*
 * The link: lld in this process (stage0/impld.cpp), the same way as src/driver.imc (LNK) does it for imp, with the same files and the same arguments for the system and the
 * architecture this is; there is no cc.  IMPLDSHOW=1 prints the arguments of ld, and a test requires this driver and imp to print the same.  This is the C of what
 * LNK, LNKLIN, LNKBSD and LNKMAC are in IMP: change the one, change the other.
 */
extern long impld(long argc, const char **argv);
extern long imprunld(long argc, long argv);
extern long impldhave(long z);
extern const char *imphostos(long z);
extern const char *imphostarch(long z);
extern long impfindlib(long out, long dir, long prefix);
extern long imphostinterp(long out);
extern long imphostlibc(long out);
extern long imphostcrtdir(long out);
extern long imphostprobe(long crt, long interp);

static const char *ldv[40];
static int ldn;
static char c1p[4096], c2p[4096], c3p[4096], cbp[4096], cep[4096], lcp[4096], lmp[4096], rtp[4096], libd[4096], dlp[4096], mad[4096];

static void
ladd(const char *a)
{
    ldv[ldn++] = a;
}

static int
havef(char *buf, const char *dir, const char *name)
{
    snprintf(buf, 4096, "%s/%s", dir, name);
    return exists(buf);
}

/* the math library, which a program that calls sqrt or pow needs and which is not in the C library on every system */
static void
laddlm(const char *dir)
{
    if (havef(lmp, dir, "libm.so") || havef(lmp, dir, "libm.a"))
        ladd("-lm");
    if (havef(lmp, dir, "libdl.so"))               /* glibc before 2.34 has dlsym and dladdr in libdl, not libc */
        ladd("-ldl");
}

static int
runld(void)
{
    int i;

    ldv[ldn] = NULL;
    if (getenv("IMPLDSHOW") != NULL) {
        for (i = 0; i < ldn; i++)
            fprintf(stderr, "%s ", ldv[i]);
        fputc('\n', stderr);
        if (impldhave(0))
            fputs("linker: lld in this process\n", stderr);
    }
    if (!impldhave(0))                          /* no lld library: lld as a program, by the name given (OpenBSD's own linker is lld, and it has no library of it) */
        return imprunld(ldn, (long)(intptr_t)ldv) != 0;
    return impld(ldn, ldv) != 0;
}

/*
 * The start files and the loader of this machine are not looked up in a table of architectures: the program learns them from itself (imphostinterp, imphostlibc, imphostcrtdir:
 * the loader and the C library this very program runs with), and a program with no loader of its own finds the files whose ELF headers are its own (imphostprobe).  The BSDs
 * keep theirs in /usr/lib, whatever the architecture.
 */
static int
trydir(const char *d)
{
    snprintf(c1p, sizeof c1p, "%s/crt1.o", d);
    if (!exists(c1p))
        return 0;
    snprintf(c2p, sizeof c2p, "%s/crti.o", d);
    snprintf(c3p, sizeof c3p, "%s/crtn.o", d);
    snprintf(libd, sizeof libd, "%s", d);
    return 1;
}

/* Linux, with the C library of glibc or musl, on any architecture */
static int
lnklin(const char *out, const char *ofile, const char *lib)
{
    int ok = 0;

    if (imphostcrtdir((long)(intptr_t)mad) && imphostinterp((long)(intptr_t)dlp))       /* what this program's own loader found */
        ok = trydir(mad);
    if (!ok && imphostprobe((long)(intptr_t)mad, (long)(intptr_t)dlp))                  /* a program with no loader of its own: the files of its machine */
        ok = trydir(mad);
    if (!ok) {
        fprintf(stderr, "impstage0: cannot link: this program has no dynamic loader of its own, and no crt1.o of this machine is under /usr/lib, /usr/lib64 or /lib; use -c to make the object\n");
        return 1;
    }
    ladd("ld.lld"); ladd("-o"); ladd(out); ladd("-dynamic-linker"); ladd(dlp);
    ladd(c1p); ladd(c2p); ladd(ofile); ladd(lib); ladd("-L"); ladd(libd); ladd("-lc"); laddlm(libd); ladd(c3p);
    return runld();
}

static int
missing(const char *what)
{
    fprintf(stderr, "impstage0: cannot link: no %s in /usr/lib\n", what);
    return 1;
}

/* FreeBSD, NetBSD and OpenBSD, on any architecture */
static int
lnkbsd(const char *os, const char *out, const char *ofile, const char *lib)
{
    const char *dl = NULL, *fc0 = NULL;
    int wh = 0, obsd = 0;

    if (strcmp(os, "freebsd") == 0) {
        dl = "/libexec/ld-elf.so.1"; fc0 = "crt1.o"; wh = 1;
    } else if (strcmp(os, "netbsd") == 0) {
        dl = "/usr/libexec/ld.elf_so"; fc0 = "crt0.o"; wh = 1;
    } else if (strcmp(os, "openbsd") == 0) {
        dl = "/usr/libexec/ld.so"; fc0 = "crt0.o"; wh = 0; obsd = 1;
    }
    if (dl == NULL) {
        fprintf(stderr, "impstage0: cannot link: linking is not supported on %s; use -c to make the object\n", *os ? os : "this system");
        return 1;
    }
    if (!havef(c1p, "/usr/lib", fc0))
        return missing(fc0);
    if (!havef(cbp, "/usr/lib", "crtbegin.o"))
        return missing("crtbegin.o");
    if (!havef(cep, "/usr/lib", "crtend.o"))
        return missing("crtend.o");
    if (wh && !havef(c2p, "/usr/lib", "crti.o"))
        return missing("crti.o");
    if (wh && !havef(c3p, "/usr/lib", "crtn.o"))
        return missing("crtn.o");
    if (obsd && !imphostlibc((long)(intptr_t)lcp) && !impfindlib((long)(intptr_t)lcp, (long)(intptr_t)"/usr/lib", (long)(intptr_t)"libc.so."))
        return missing("libc.so.MAJOR.MINOR");
    if (!imphostinterp((long)(intptr_t)dlp))    /* the loader this program has, else the system's */
        snprintf(dlp, sizeof dlp, "%s", dl);
    havef(rtp, "/usr/lib", "libcompiler_rt.a");
    ladd("ld.lld"); ladd("--eh-frame-hdr"); ladd("-dynamic-linker"); ladd(dlp); ladd("-o"); ladd(out);
    ladd(c1p);
    if (wh)
        ladd(c2p);
    ladd(cbp); ladd(ofile); ladd(lib);
    if (obsd) {
        ladd(lcp);
        if (impfindlib((long)(intptr_t)lmp, (long)(intptr_t)"/usr/lib", (long)(intptr_t)"libm.so."))
            ladd(lmp);
    } else {
        ladd("-L"); ladd("/usr/lib"); ladd("-lc"); laddlm("/usr/lib");
    }
    if (exists(rtp))
        ladd(rtp);
    ladd(cep);
    if (wh)
        ladd(c3p);
    return runld();
}

/* macOS: the SDK and -lSystem, for the two architectures it has (arm64, x86_64) */
static int
lnkmac(const char *ha, const char *out, const char *ofile, const char *lib)
{
    const char *sdk, *ar = NULL, *mv = NULL;

    if (strcmp(ha, "aarch64") == 0) {
        ar = "arm64"; mv = "11.0";
    } else if (strcmp(ha, "x86_64") == 0) {
        ar = "x86_64"; mv = "10.13";
    }
    if (ar == NULL) {
        fprintf(stderr, "impstage0: cannot link: macOS on %s: only arm64 and x86_64 are supported; use -c to make the object\n", *ha ? ha : "this architecture");
        return 1;
    }
    sdk = getenv("SDKROOT");
    if (sdk == NULL || *sdk == '\0') {
        sdk = NULL;
        snprintf(libd, sizeof libd, "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk");
        if (exists(libd))
            sdk = libd;
    }
    if (sdk == NULL) {
        snprintf(libd, sizeof libd, "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk");
        if (exists(libd))
            sdk = libd;
    }
    if (sdk == NULL) {
        fprintf(stderr, "impstage0: cannot link: no macOS SDK (set SDKROOT, or install the Command Line Tools or Xcode)\n");
        return 1;
    }
    ladd("ld64.lld"); ladd("-arch"); ladd(ar); ladd("-platform_version"); ladd("macos"); ladd(mv); ladd(mv);
    ladd("-syslibroot"); ladd(sdk); ladd("-o"); ladd(out); ladd(ofile); ladd(lib); ladd("-lSystem");
    return runld();
}

#ifdef _WIN32
/*
 * Windows, with mingw-w64 (MSYS2's ucrt64 tree, or imp-sysroot's windows-ucrt): the files of the C library are under a root, IMPSYSROOT or the directory above the one this program
 * is in; the start file crt2.o and libmingw32.a are in ROOT/lib (MSYS2), ROOT/usr/x86_64-w64-mingw32/lib or ROOT/x86_64-w64-mingw32/lib.  The UCRT is linked where libucrt.a is
 * there, msvcrt (IMPCRT=msvcrt) if it is asked for; the runtime library has to be the one made for the same C runtime.  The same arguments as src/driver.imc LNKCROSSWIN.
 */
static int
lnkwin(const char *ha, const char *out, const char *ofile, const char *lib)
{
    char root[PATH_MAX], d[PATH_MAX], gd[PATH_MAX], *slash;
    const char *sr = getenv("IMPSYSROOT"), *crt = getenv("IMPCRT"), *pm = NULL;
    static const char *const cand[] = { "%s/lib", "%s/usr/x86_64-w64-mingw32/lib", "%s/x86_64-w64-mingw32/lib", "%s/usr/lib" };
    int i, ok = 0, ucrt;
    WIN32_FIND_DATAA fd;
    HANDLE h;

    if (strcmp(ha, "x86_64") == 0)
        pm = "i386pep";
    else if (strcmp(ha, "i386") == 0)
        pm = "i386pe";
    else if (strcmp(ha, "aarch64") == 0)
        pm = "arm64pe";
    if (pm == NULL) {
        fprintf(stderr, "impstage0: cannot link: Windows on %s is not supported; use -c to make the object\n", ha);
        return 1;
    }
    if (sr != NULL && *sr)
        snprintf(root, sizeof root, "%s", sr);
    else if (winexepath(root, sizeof root) == 0 && (slash = strrchr(root, '/')) != NULL) {
        *slash = '\0';                         /* ROOT/bin/imp.exe: ROOT */
        if ((slash = strrchr(root, '/')) != NULL)
            *slash = '\0';
    } else
        root[0] = '\0';
    for (i = 0; i < 4 && !ok; i++) {
        snprintf(d, sizeof d, cand[i], root);
        snprintf(c1p, sizeof c1p, "%s/crt2.o", d);
        snprintf(lcp, sizeof lcp, "%s/libmingw32.a", d);
        ok = exists(c1p) && exists(lcp);
    }
    if (!ok) {
        fprintf(stderr, "impstage0: cannot link: no crt2.o and libmingw32.a under %s/lib, %s/usr/x86_64-w64-mingw32/lib or %s/x86_64-w64-mingw32/lib (IMPSYSROOT names the root of a mingw-w64 tree)\n", root, root, root);
        return 1;
    }
    snprintf(libd, sizeof libd, "%s", d);
    snprintf(gd, sizeof gd, "%s/libgcc.a", d);   /* libgcc.a beside the start files (imp-sysroot puts it there) or in lib/gcc/TRIPLE/VERSION */
    if (!exists(gd)) {
        char pat[PATH_MAX];

        gd[0] = '\0';
        snprintf(pat, sizeof pat, "%s/gcc/x86_64-w64-mingw32/*", d);
        if ((h = FindFirstFileA(pat, &fd)) != INVALID_HANDLE_VALUE) {
            do {
                if (fd.cFileName[0] != '.') {
                    snprintf(gd, sizeof gd, "%s/gcc/x86_64-w64-mingw32/%s", d, fd.cFileName);
                    break;
                }
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    } else
        snprintf(gd, sizeof gd, "%s", d);
    snprintf(rtp, sizeof rtp, "%s/libucrt.a", d);
    ucrt = exists(rtp) && !(crt != NULL && strcmp(crt, "msvcrt") == 0);
    ladd("ld.lld"); ladd("-m"); ladd(pm); ladd("-o"); ladd(out); ladd(c1p); ladd(ofile); ladd(lib);
    ladd("-L"); ladd(libd);
    if (gd[0] && strcmp(gd, d) != 0) {
        ladd("-L"); ladd(gd);
    }
    ladd("-lmingw32"); ladd("-lmoldname"); ladd("-lmingwex"); ladd("-lgcc"); ladd(ucrt ? "-lucrt" : "-lmsvcrt");
    ladd("-ladvapi32"); ladd("-lshell32"); ladd("-luser32"); ladd("-lkernel32");
    return runld();
}
#endif

static int
link_exe(const char *out, const char *ofile, const char *lib)
{
    const char *os = imphostos(0), *ha = imphostarch(0);

    ldn = 0;
#ifdef _WIN32
    if (strcmp(os, "windows") == 0)
        return lnkwin(ha, out, ofile, lib);
#endif
    if (strcmp(os, "linux") == 0)
        return lnklin(out, ofile, lib);
    if (strcmp(os, "darwin") == 0)
        return lnkmac(ha, out, ofile, lib);
    return lnkbsd(os, out, ofile, lib);
}

static int
driver_main(int argc, char **argv)
{
    char dir[PATH_MAX], root[PATH_MAX], ofile[4096], base[PATH_MAX];
    char *irbuf = NULL, *obj = NULL;
    size_t irlen = 0, objlen = 0;
    char syntax[PATH_MAX], ffi[PATH_MAX], utf8[PATH_MAX], lib[PATH_MAX], tmpbase[PATH_MAX];
    const char *outname = NULL, *sw = NULL;
    int stop = 'x', i = 1, rc = 0, nfiles, k, sir = 0;
    char **kargv, **csyn = calloc((size_t)argc + 1, sizeof *csyn), **hdrs = calloc((size_t)argc + 1, sizeof *hdrs);
    int ncsyn = 0, nhdrs = 0;
    size_t blen;

    if (csyn == NULL || hdrs == NULL)
        return 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-S") == 0) {
            stop = 'S';
            sir = 0;
        } else if (strcmp(argv[i], "-Sir") == 0) {
            stop = 'S';
            sir = 1;
        } else if (strcmp(argv[i], "-c") == 0)
            stop = 'o';
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            outname = argv[++i];
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            sw = argv[++i];
        else if (strcmp(argv[i], "-H") == 0 && i + 1 < argc)
            hdrs[nhdrs++] = argv[++i];                 /* a file of declarations, read in front of each source */
        else if (strcmp(argv[i], "-C") == 0 && i + 1 < argc)
            csyn[ncsyn++] = argv[++i];                 /* a file of syntax or declarations, as the tape's /C: read in the order given, before the sources */
        else {
            fprintf(stderr, "impstage0: unknown option %s\n", argv[i]);
            return 2;
        }
        i++;
    }
    if (!llvmhave(0)) {
        fputs("impstage0: this compiler was built without the LLVM libraries, which it needs\n", stderr);
        return 2;
    }
    if (i >= argc) {
        fputs("usage: impstage0 [-S | -Sir | -c] [-o OUT] [-s LETTERS] [-C SYNTAX] [-H DECLARATIONS] FILE.imp ...\n", stderr);
        return 2;
    }
    nfiles = argc - i;

    /* where the parts are */
    if (exe_dir(argv[0], dir, sizeof dir) != 0) {
        fputs("impstage0: cannot find myself\n", stderr);
        return 1;
    }
    if (strlen(dir) + 4 >= sizeof root)
        return 1;
    strlcpy(root, dir, sizeof root);
    strlcat(root, "/..", sizeof root);
    snprintf(syntax, sizeof syntax, "%s/src/syntax.imc", root);
    if (exists(syntax)) {                       /* the source tree */
        snprintf(ffi, sizeof ffi, "%s/lib/ffi.imc", root);
        snprintf(lib, sizeof lib, "%s/build/lib/libimp.a", root);
        snprintf(tmpbase, sizeof tmpbase, "%s/tmp", root);     /* the tree's own (gitignored) tmp/ */
    } else {                                    /* installed */
        snprintf(syntax, sizeof syntax, "%s/share/imp/syntax.imc", root);
        snprintf(ffi, sizeof ffi, "%s/share/imp/ffi.imc", root);
        snprintf(lib, sizeof lib, "%s/lib/imp/libimp.a", root);
        snprintf(tmpbase, sizeof tmpbase, "/tmp");              /* installed: the system's temporary directory */
    }
    override(syntax, sizeof syntax, "IMPSYNTAX");
    override(ffi, sizeof ffi, "IMPFFI");
    override(lib, sizeof lib, "IMPLIB");
    snprintf(utf8, sizeof utf8, "%s", ffi);                /* the symbols of UTF-8 are beside the C interface (lib/utf8.imc) */
    if (strrchr(utf8, '/') != NULL)
        strlcpy(strrchr(utf8, '/') + 1, "utf8.imc", sizeof utf8 - (size_t)(strrchr(utf8, '/') + 1 - utf8));
    snprintf(base, sizeof base, "%s", argv[i]);
    blen = strlen(base);
    if (blen > 4 && (strcmp(base + blen - 4, ".imp") == 0 || strcmp(base + blen - 4, ".imc") == 0))
        base[blen - 4] = '\0';

    imptmpbase(tmpbase);                        /* TMPDIR, else tmp/ of the source tree, else /tmp: used only if a file is needed */

    /* the kernel, in this process */
    kargv = calloc((size_t)nfiles + (size_t)ncsyn + 2 * (size_t)nhdrs + 10, sizeof *kargv);
    k = 0;
    kargv[k++] = "imps0";
    if (sw != NULL) {
        kargv[k++] = "-s";
        kargv[k++] = (char *)sw;
        dup2(2, 1);                             /* the dumps go with the messages */
    } else
        imp_quiet = 1;
    kargv[k++] = syntax;
    kargv[k++] = ffi;
    kargv[k++] = utf8;
    for (int c = 0; c < ncsyn; c++)
        kargv[k++] = csyn[c];
    for (int h = 0; h < nhdrs; h++) {
        kargv[k++] = "-H";
        kargv[k++] = hdrs[h];
    }
    for (; nfiles > 0; nfiles--, i++)
        kargv[k++] = argv[i];
#ifdef _WIN32
    if ((kernel_ir = winmemfile()) == NULL) {            /* no open_memstream: an anonymous temporary file */
        perror("the IR in memory");
        return 1;
    }
    rc = kernel_main(k, kargv);
    if (rc != 0 || winmemslurp(kernel_ir, &irbuf, &irlen) != 0) {
        if (rc != 0)
            fclose(kernel_ir);
        free(irbuf);
        return 1;
    }
#else
    if ((kernel_ir = open_memstream(&irbuf, &irlen)) == NULL) {
        perror("open_memstream");
        return 1;
    }
    rc = kernel_main(k, kargv);
    if (fclose(kernel_ir) != 0 || rc != 0) {
        free(irbuf);
        return 1;
    }
#endif
    kernel_ir = NULL;
    fflush(NULL);

    {                                               /* LLVM in the process */
        if (stop == 'S' && sir)
            rc = llvmsave(irbuf, irlen, outname ? outname : strcat(base, ".ll")) != 0;
        else if (stop == 'S')
            rc = llvmasm(irbuf, irlen, outname ? outname : strcat(base, ".s")) != 0;
        else if (stop == 'o')
            rc = llvmobj(irbuf, irlen, outname ? outname : strcat(base, ".o")) != 0;
        else if (llvmobjmem(irbuf, irlen, &obj, &objlen) != 0 || imptmpobj(obj, objlen, ofile) != 0)
            rc = 1;
        else
            rc = link_exe(outname ? outname : base, ofile, lib);
    }
    free(irbuf);
    free(obj);
    return rc;                                      /* (the temporary directory, if one was made, is removed at exit) */
}

int
main(int argc, char **argv)
{
    const char *name = strrchr(argv[0], '/');

#ifdef _WIN32
    {                                           /* a path with \ (the program is started as impstage0 or impstage0.exe) */
        const char *bs = strrchr(argv[0], '\\');

        if (bs != NULL && (name == NULL || bs > name))
            name = bs;
    }
#endif
    name = name ? name + 1 : argv[0];
    if (strncmp(name, "impstage", 8) == 0)
        return driver_main(argc, argv);
    return kernel_main(argc, argv);
}
