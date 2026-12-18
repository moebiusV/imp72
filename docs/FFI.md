# Calling C from IMP72, and IMP72 from C

## IMP72 from C

A `SUBR` is a C function. IMP72 passes arguments by reference, so each
parameter is a pointer to a 64-bit word and the result is a 64-bit word.
`SUBR ADD2(A,B) IS A+B` is `int64_t ADD2(int64_t *, int64_t *)`. A caller
declares the result `int64_t`, never `long`: on a 32-bit host the word is a
`long long`. `lib/imp.h` names it: `typedef int64_t imp_word;`, so that a C
caller writes `imp_word ADD2(imp_word *, imp_word *)`. A routine does not
declare the C type of its result: the word is the whole of what an IMP routine
returns, and a result that is a pointer, a double (its bits) or a smaller integer
is that word, read as the C caller knows it is. More than six parameters go on the stack as the C ABI puts
pointers.

A symbol is the name exactly as written. IMP72 names are case sensitive, as the
original's are, and nothing is folded: `ADD2` is `ADD2`, and a C caller says
`ADD2`. An IMP program calls a C function by its own name: `CCALL strlen(P)`,
`CCALL LLVMGetHostCPUName(0)`. A name may contain `_`.

A variable declared `COMMON` is a global symbol, so C declares it
`extern int64_t X;` (`X IS COMMON;`, or `A IS COMMON,8 LONG;` for an array).
Any other variable belongs to its module, as in the original, and C cannot see
it. `tests/native/*_main.c` are C programs that call IMP.

`imp-exports` (`tools/exports.imp`, `man imp-exports`) writes the declarations for you, for C, Zig or Rust, from the sources:

    imp-exports -c -n mylib -o mylib.h mylib.imp      # int64_t ADD2(int64_t *A, int64_t *B); extern int64_t TAB[8]; ...
    imp-exports -z mylib.imp                          # pub extern fn ADD2(A: *i64, B: *i64) i64;
    imp-exports -r mylib.imp                          # extern "C" { pub fn ADD2(A: *mut i64, B: *mut i64) -> i64; }

A C program with a `main` of its own starts the runtime itself: `imp_init(argc, argv)`
first (`lib/imp.h` declares it), so that the IMP routines find the command line
(`CCALL impargc(0)` and `CCALL impargvp(0)`), and `imp_run()` where it wants the
main program of an IMP source (the statements before its first `SUBR`; it returns
the value of the last). A source with no main program has no `imp_run`, and a
program that never calls it does not link one. The `main` of the library, which a
program with a `main` of its own does not link, is these two calls.
`tests/native/initmain_main.c` is such a program.

A routine that C calls with its arguments by value (the comparison of `qsort`, a
signal handler) is a callback, declared with `CALLBACK` (below).

## C from IMP72, arguments by value

`lib/ffi.imc` (read by both compilers after the language's syntax) adds

    CCALL NAME(A, B, ...)

which calls the C function `NAME` with the values of its arguments and
returns its result as a word. `CCALL` is always written for a call to C; a plain
`NAME(A, B)` is a call by reference, to an IMP routine. At most 16 arguments.
`LOC(X)` is the address of X. Registers and stack are used as the target's C ABI
uses them.

A function that is not declared is called with a fixed number of arguments,
each one word (type `long`): the arguments are integers or addresses, a string
constant is passed as the address `LOC('text')`, and the result is the integer
of a pointer's size. A pointer or a `long` comes back right. An `int` result
arrives in half a register with undefined upper bits on a 64-bit host: mask it
(`AND 4294967295`) before comparing it with a negative number or a 64-bit
value. A `double` or a `float` cannot cross such a call. A C function that
takes a variable number of arguments (`printf`, `snprintf`, `sscanf`, `open`,
`fcntl`, `ioctl`, `syscall`, `execl`) must be declared with `...`, as in
`EXTERNAL INT printf(PTR, ...);`, before its first call in the compilation
unit: the calling convention of a variadic function differs from that of a
fixed one on several targets, and a call of it as a fixed one is wrong there.
A declaration (below) removes these limits.

### Declarations of C functions

A statement gives the types of a C function once:

    EXTERNAL INT puts(PTR);
    EXTERNAL DOUBLE ldexp(DOUBLE, INT);
    EXTERNAL PTR malloc(SIZE);
    EXTERNAL VOID free(PTR);
    EXTERNAL INT printf(PTR, ...);          # variadic #
    EXTERNAL LONG write(INT, PTR, SIZE);

The grammar is

    EXTERNAL result name ( )
    EXTERNAL result name ( type , type ... )
    EXTERNAL result name ( type , type , ... )
    EXTERNAL result name ( ... )

The types are C's, written in capitals (names are case sensitive):

| type | C type | the word the program sees |
|---|---|---|
| `CHAR`, `SHORT`, `INT` | `signed char`, `short`, `int` | sign-extended |
| `UCHAR`, `USHORT`, `UINT` | the unsigned ones | zero-extended |
| `LONG`, `ULONG`, `SIZE` | `long`, `unsigned long`, `size_t` | sign- or zero-extended from the width of a C `long`, 32 bits where the pointers are 32 bits |
| `LLONG`, `ULLONG` | `long long`, `unsigned long long` | 64 bits everywhere |
| `PTR` | any pointer | zero-extended from the width of a pointer |
| `DOUBLE`, `FLOAT` | `double`, `float` | a `REAL` (the bits of a double) |
| `VOID` | `void` | 0; a result only, or the whole parameter list: `(VOID)` is no parameter |

The name is the C name as written; `!name!` writes a name that is not an IMP
name. Three dots after the last type declare a function of a variable number of
arguments. A declaration is a statement and holds to the end of the
compilation unit (a file); a function declared in one file and called in
another is declared in each. The type names are not reserved: a variable may
be called `INT`.

For a call `CCALL NAME(ARGS)` of a declared function the compiler:

- counts the arguments: a wrong number is a compile-time error (`CCALL puts
  TAKES 1 ARGUMENTS, NOT 2.`); a variadic function takes at least the declared
  ones;
- converts each argument as C would. An integer is truncated to the width of
  its type, so a `CHAR` parameter given 353 receives 97. A `PTR` takes a word
  as its value, or a string constant directly: `CCALL puts('hello')` passes the
  address of the bytes, ended by a zero byte, with no `LOC`. A `DOUBLE` or
  `FLOAT` takes a `REAL` or an integer, which is converted to real (`CCALL
  ldexp(3,2)` passes 3.0); a `REAL` given to an integer type or a `PTR` is
  converted to an integer, as `FIX` does;
- gives the arguments beyond the declared ones of a variadic call C's default
  promotions: a `REAL` is a `double`, passed in a floating-point register with
  the count of such registers set for the callee, and an integer is a `long`. An
  argument with no declared type cannot be told to be an address, so a string
  constant is the word of its characters there: the address is `LOC('text')`;
- makes the result the word the program sees (table above); the call has the
  type real for `DOUBLE` and `FLOAT`, so it mixes with other reals.

A function declared twice with different types, declared after a call of it
that had no declaration, or declared with a type name that is not C's, is a
compile-time error. A function called with `CCALL` and not declared is called with a fixed
number of word arguments.
In the IR a declared function is named `NAME@SIGNATURE` in the call: the
signature is a letter for the result and one for each argument (`c C s S i I l L
q Q z p d f v` for `CHAR UCHAR SHORT USHORT INT UINT LONG ULONG LLONG ULLONG
SIZE PTR DOUBLE FLOAT VOID`), with a dot before the arguments of a variadic call
that have no declared type: `printf@ip.d` is `int printf(ptr, ...)` called with
a double. A `DOUBLE`, `FLOAT`, `LLONG` or `ULLONG` argument is the address of
the 64-bit word `imp_cw0` to `imp_cw15`, stored just before the call, because the
call of the IR cannot carry 64 bits on a 32-bit machine. Both writers of LLVM
IR make the call with the types (`declare i32 @puts(ptr)`, `call double
@ldexp(double %x, i32 signext %n)`, `call i32 (ptr, ...) @printf(ptr %f, double
%x)`), so LLVM's calling convention for the target does the rest: the floating
point registers, the count of vector registers of a variadic call on x86-64,
the 32-bit machines. The call has the type long on every machine, whatever the
result is, so the 32-bit targets do not truncate a 64-bit result.

### Callbacks: an IMP routine that C calls

A `SUBR` takes its arguments by reference, so its address cannot be handed to C
for a call with C's arguments by value (`LOC(CMP)` is the address of the
routine itself, whose parameters are pointers to the values C passed). A
`CALLBACK` declaration gives a `SUBR` the C signature of the call:

    CALLBACK INT CMP(PTR, PTR);
    CALLBACK VOID CATCH(INT);
    CALLBACK DOUBLE HALVE(DOUBLE);
    CALLBACK VOID BYE(VOID);

The grammar is that of `EXTERNAL` without the dots:

    CALLBACK result name ( )
    CALLBACK result name ( type , type ... )

The types are those of the declarations of C functions (table above), and
`(VOID)` is no parameter. `CALLBACK(NAME)` is the address of a C function that
calls the subroutine `NAME`; it is an expression whose value is an address, and
it goes wherever a pointer to a function goes:

    CCALL qsort(LOC(ARR), 8, 8, CALLBACK(CMP));
    CCALL signal(2, CALLBACK(CATCH));
    CCALL atexit(CALLBACK(BYE));

    SUBR CMP(A, B) IS (
      [A] < [B] => RETURN 0-1;
      [A] = [B] => RETURN 0;
      1)

The C function made for the callback (the thunk) takes C's arguments with C's
types in the registers and on the stack of the target, converts each to a word,
puts the word in a variable of its own, and calls the subroutine with the
addresses of the variables, as any call of a `SUBR` passes them. The words are
the ones of a declared C function's result (table above): a signed type is
sign-extended, an unsigned type and `PTR` are zero-extended, `DOUBLE` and
`FLOAT` are a `REAL`. A parameter declared `PTR` is therefore the address C
passed: in `CMP`, `A` is the address of an element, and `[A]` is the element. The
word the subroutine returns is converted to the result type: an integer type
takes the low bits (`RETURN 0-1` is the `int` -1), `PTR` takes the word as an
address, `DOUBLE` and `FLOAT` take a `REAL`, `VOID` ignores it. A `REAL` is not
converted to an integer there, as the subroutine's value is a word.

The thunk is an internal function of the object file, named `NAME@SIGNATURE`
(the signature is that of a typed call, below), made at the first
`CALLBACK(NAME)` of the file. Two files that take the address of the same
callback have each a thunk of their own, and `CALLBACK(NAME)` is not the same
address in both. The subroutine itself need not be in the file: a file that has
the declaration and the expression calls the symbol `NAME`, which another file
defines.

Compile-time checks:

- `CALLBACK(NAME)` of a name that no `CALLBACK` declaration gave a signature is
  an error (`NOPE IS NOT DECLARED A CALLBACK.`);
- a `SUBR` defined after the declaration has as many parameters as the
  declaration, else `CALLBACK CMP HAS 2 PARAMETERS IN ITS DECLARATION AND THE
  SUBR HAS 1.` (declare before the `SUBR` to have the check);
- a name declared twice with different types, or with a type that is not C's, is
  an error, as for `EXTERNAL`;
- `CCALL CMP(...)` of a callback is an error: the name is a `SUBR`, called
  without `CCALL`, and its arguments are references.

The variables of an IMP routine are static, so a callback that is entered again
while it runs (a signal handler that interrupts the same routine, a comparison
that calls `qsort`, a thread that runs it while another does) shares its
variables and the temporaries of its calls with the earlier entry. This is how
IMP routines work (`docs/LANGUAGE-NOTES.md`); a callback that can be re-entered
keeps what it needs in the stack of its caller or does not use variables that a
second entry changes. The runtime library of IMP is not thread safe, so a
callback that a C thread calls (`pthread_create`) does not use `PRINT`, `READ`
or the other routines of the library while another thread does.

### Calling a function through a pointer

A C function pointer that a program receives (an address from `dlsym`, a field
of a structure, a callback's own `CALLBACK(NAME)`) is called with C's types by a
declaration of the signature:

    FNPTR INT CMPCALL(PTR, PTR);
    FNPTR DOUBLE HALVECALL(DOUBLE);
    FNPTR INT PRINTCALL(PTR, ...);

with the grammar of `EXTERNAL`: `FNPTR result name ( type , ... )`, the dots for a
function of a variable number of arguments. The name is then called with the
function as its first argument, an address; the others are the arguments of C's
call, converted as for a declared function:

    R := CCALL CMPCALL(F, LOC(X), LOC(Y));
    X := CCALL HALVECALL(F, 5.0);
    CCALL PRINTCALL(F, 'a=%d%c', 42, 10);

The first argument is counted: a declaration with one type is called with two
arguments (`CCALL PC TAKES 2 ARGUMENTS, NOT 3.`). At most 15 types are declared.
The result is the word the program sees, as for `EXTERNAL`. In the IR the call is
`impcallt@SIGNATURE`, the signature of a typed call with a `p` (the function)
after the letter of the result; the writers of LLVM IR make an indirect call with
the types.

The name of a `FNPTR` declaration belongs to the file as the name of a declared
C function does. It is not a symbol: no C function by that name is called.

### Structure layouts

A C structure is memory at an address. A `STRUCT` statement declares the layout
of one, and `FIELD` reads and writes a field of the structure at an address with
the field's type, in place of byte offsets written by hand:

    STRUCT TIMESPEC (LONG SEC, LONG NSEC);
    T := CCALL malloc(SIZEOF(TIMESPEC));
    FIELD(T, TIMESPEC.SEC) := 5;
    X := FIELD(T, TIMESPEC.NSEC);
    OFFSETOF(TIMESPEC, NSEC)

The grammar is

    STRUCT name ( type field , type field [ N ] , structname field , ... )
    SIZEOF ( name )
    OFFSETOF ( name , field )          OFFSETOF ( name , field . field ... )
    FIELD ( P , name . field )         FIELD ( P , name . field . field ... )
    FIELD ( P , name . field , I )

A field type is one of the types of the declarations of C functions except
`VOID`, or a structure declared earlier in the file, which makes the field a
nested structure. `type field[N]` is an array of `N` elements, `N` a positive
constant. Field names are case sensitive and unique in their structure. A
declaration holds to the end of the file, as a declaration of a C function does.
A structure name cannot be a type name of C.

**Layout.** The compiler computes the offsets for the machine the program is
compiled for (`--target`, else the host) by the rules of a C compiler: a field
is placed at the next multiple of its alignment, an array has the alignment of
its element, a nested structure the alignment of its most aligned field, and the
size of a structure is rounded up to its alignment.

| type | size | alignment |
|---|---|---|
| `CHAR`, `UCHAR` | 1 | 1 |
| `SHORT`, `USHORT` | 2 | 2 |
| `INT`, `UINT`, `FLOAT` | 4 | 4 |
| `LONG`, `ULONG`, `SIZE`, `PTR` | 8, or 4 where pointers are 32 bits | the size |
| `LLONG`, `ULLONG`, `DOUBLE` | 8 | 8; 4 on the i386 |

`SIZEOF(name)` is the size of a structure, and also of a type of C
(`SIZEOF(PTR)` is the width of a pointer). `OFFSETOF` and `SIZEOF` are
constants. The offsets of the `STRUCT` above are 0 and 8, and 0 and 4 where a
`long` is 32 bits.

**Access.** `FIELD(P, name.field)` is the field of the structure at the address
`P`, an expression of any kind (a pointer from `malloc`, `LOC(X)`, a pointer
that C returned). It is a value and a place to store to: it is used in
expressions, as an argument of `CCALL`, and on the left of `:=`. The path
`name.outer.inner` reaches a field of a nested structure. `FIELD(P, name.field, I)` is element `I` of
a field that is an array, counted from 0 and not checked. An element of an
array of structures is reached by adding its offset to the address:
`FIELD(P+(I*SIZEOF(name)), name.field)`.

A value read has the type of the field, converted as the result of a declared
function is (table of the declarations): a signed type is sign-extended, an
unsigned type and `PTR` are zero-extended, `DOUBLE` and `FLOAT` are a `REAL`
(and the expression has the type real). A store converts to the type of the
field: an integer type takes the low bits of an integer, an integer field
given a `REAL` takes its integer part (as `FIX` does), a `DOUBLE` or `FLOAT`
field given an integer takes it converted to real, `FLOAT` rounds to single
precision. A store changes the bytes of its field and no others. The value of a
store used as an expression is the value that was stored before conversion.

    STRUCT REC (INT KEY, DOUBLE W);
    CALLBACK INT BYKEY(PTR, PTR);
    ...
    CCALL qsort(A, N, SIZEOF(REC), CALLBACK(BYKEY));
    SUBR BYKEY(X, Y) IS (
      FIELD(X, REC.KEY) < FIELD(Y, REC.KEY) => RETURN 0-1;
      FIELD(X, REC.KEY) = FIELD(Y, REC.KEY) => RETURN 0;
      1)

**Errors** found at compile time: a structure declared twice or named as a type
of C; a field declared twice; a field type that is not a type of C or a
structure declared earlier, or is `VOID`; an array length that is not a positive
constant; a structure with no field; `SIZEOF` of a name that is neither;
`OFFSETOF` or `FIELD` of a structure or field that does not exist; an array
field used without an element, or a field that is not an array used with one; a
field of a structure type used as a value (name a field of it); a path through
a field that is not a structure.

In the IR the access is one typed load or store at the address plus the offset:
the type of the memory is `i8`, `i16`, `i32`, `i64`, `float` or `double`, with
`sext` or `zext` to the word on a load and `trunc` on a store. A `DOUBLE` field
is moved as its 64 bits, a `FLOAT` field through `fpext` and `fptrunc`.

Examples that run in the suite: `tests/native/structs.imp` (a structure with
every type and padding, nested structures, arrays, a round trip of every type
with negative numbers, `struct tm` filled by `strptime`, an array of structures
sorted by `qsort`) and the errors in `tests/cli/run.sh`.

`X IS EXTERNAL;` declares a variable defined elsewhere, in the C library for
example (`!environ! IS EXTERNAL;`); nothing is defined here, and `LOC(X)` is its
address. `!name!` writes a name that is not an IMP name.

`CCALL impcallp(F, A, ...)` and `CCALL impcallw(F, A, ...)` call the function
at address F with arguments by value. The result of `impcallp` is a C `long`;
that of `impcallw` is a 64-bit word. `CCALL impcallw(LOC(TWICE), LOC(Y))`
calls an IMP routine through its address; its arguments are references, so
they are addresses.

Examples that run in the suite:

- `tests/native/ffi2.imp`: `CCALL strlen(P)` with a pointer from C;
  `CCALL qsort(LOC(ARR),N,8,LOC(CMP))` with an IMP `SUBR` as the comparison (its
  parameters are pointers to the elements, which is what `qsort` passes);
  `CCALL printf(LOC('...'),A,B)` with a string constant (a string constant is
  bytes, so its address is a C string); a `COMMON` array that the C side sorts
  and reads.
- `tests/native/extcall.imp`: `EXTERNAL`, `impcallw` (both calls are of routines of IMP, whose result is an IMP word: `impcallp` gives a C `long`, which on a 32 bit big endian machine, MIPS, is the high half of the word, 0 for a small number; the test had `impcallp` for one of them and gave 0 there, found on mips-linux-gnu under qemu, 2026-12-18).
- `tests/native/cdecl.imp`: declared functions with `double` and `float`
  arguments and results (`ldexp`, `ldexpf`, `strtod`, `copysignf`, `frexp`),
  `snprintf` and `printf` with a `REAL`, `puts` with a string constant,
  `malloc` and `free`, an `int` result of -1, a `uint` result, a call from a
  `SUBR`.
- `tests/native/cdecl2.imp`: every integer type as parameter and as result, a
  function with no parameter, `VOID`.
- `tests/native/callback.imp`: `qsort` and `bsearch` with an IMP comparison, a comparison
  that calls IMP code and a declared C function, `signal` and `raise`, `atexit`, and
  callbacks and calls through a pointer with every kind of type (`CHAR`, `UCHAR`,
  `SHORT`, `UINT`, `LLONG`, `FLOAT`, `DOUBLE`, `PTR`, `VOID`), `printf` through a pointer.
- `tests/cli/run.sh`: the compile-time errors.

A `REAL` shared with C (a `COMMON REAL`, an array of them) is an IEEE 754
double in a word that is the double's own bits. C code converts with
`imp_real_to_double` and `imp_double_to_real` from `lib/imp.h`
(`tests/native/realffi.imp`).

### Declarations from a header

The tool `imp-cimport` (`tools/cimport.imp`; in the source tree `sh
tools/imptool.sh cimport ARGS`) reads the declarations of a C header and writes
the statements above for them, so that a program does not retype the types of
the C functions it calls.

    imp-cimport [-n NAME] [-p PREFIX] [-D MACRO] [-I DIR] [-o FILE] HEADER
    imp-cimport [-n NAME] [-p PREFIX] [-o FILE] -i FILE

The C preprocessor (`$CC -E`, `cc` by default) reads `#include <HEADER>`, or
`-i` names a file (`-` is the standard input) of text that it made, and then no
other program runs. The output is a fragment of IMP72 source. A declaration holds
to the end of the file, and the compiler reads no header, so the fragment goes in
front of the program's source. `-H FILE` of `imp` does it, for every source of the
command line, so that a declaration is written once:

    imp-cimport -n qsort -n malloc -o decls.imp stdlib.h
    imp -H decls.imp a.imp b.imp

(`cat decls.imp prog.imp > all.imp` does the same for one source.) The file is read
in front of each source and is part of it, which `-C FILE` is not: a file named with
`-C` is a unit of its own, ends at its `%%`, and what it declares does not reach the
unit that follows.

Header files are big (`stdio.h` declares 90 functions and includes `bits/*.h`):
`-n NAME` declares only that name and `-p PREFIX` the names that start with it;
both may be repeated, and they select functions, structures (by tag or by
typedef name) and enumerators alike. Without them every name of the text is
declared. A `-n` name that nothing declares is reported on the standard error.
A structure that a selected structure contains is declared before it without
being named.

**What is written.** Each function prototype is an `EXTERNAL` statement:

    EXTERNAL INT puts(PTR);
    EXTERNAL SIZE strlen(PTR);
    EXTERNAL INT printf(PTR, ...);
    EXTERNAL VOID !PRINT!(INT);

The types are those of the table of declarations. `size_t` is `SIZE`; every
other typedef name is followed through the typedefs of the text to the C type
it stands for (`ssize_t` is `LONG` where it is `long` and `INT` where it is
`int`, `uint8_t` is `UCHAR`, `time_t` is `LONG`); every pointer, array
parameter and function pointer is `PTR`; `_Bool` is `UCHAR`; `char` is `CHAR`, a signed type, also where C's `char` is
unsigned (the size and the alignment are the same); an enumeration is `INT`. `const`, `volatile`, `restrict`, `static`, `extern`, `inline`,
`__extension__`, `__attribute__((...))` and `__asm__("...")` are ignored. A
function with `()` is `(...)`, with `(void)` is `(VOID)`. A function whose body
is in the header (a `static inline` one) is not a declaration.

Each structure is a `STRUCT` statement under its tag (under the typedef name
for a structure without one), with the types of its members, `type name[N]`
for arrays (a multi-dimensional array is flattened to its element count) and
the name of an earlier structure for a member that is a structure:

    STRUCT timespec (LONG tv_sec, LONG tv_nsec);
    STRUCT tm (INT tm_sec, INT tm_min, INT tm_hour, INT tm_mday, INT tm_mon, INT tm_year, INT tm_wday, INT tm_yday, INT tm_isdst, LONG tm_gmtoff, PTR tm_zone);

The offsets are computed by the compiler for the machine the program is
compiled for (the rules of the table of layouts), and `tests/cimport` compares
them with `offsetof` of the C compiler for `struct tm`, `timespec` and, on
Linux, `stat`, `dirent` and `timeval`. A typedef name of a structure is not a
second `STRUCT`; the program says `FIELD(P, tm.tm_sec)` with the tag.

Each enumerator whose value is a number, an earlier enumerator, or an
expression of those with `+ - * / % << >> & ^ | ~ !` and parentheses is a
`LET`:

    LET GREEN=5;
    LET MAUVE=18446744073709551613;   # -3 #

`LET` takes a number, so a negative value is written as its 64-bit pattern
(it is the same word) with the signed value in a comment. `-D MACRO` (a
macro of the header, evaluated by the C compiler; repeatable) writes
`LET MACRO=value;` for an integer macro (`EOF`, `BUFSIZ`, `SEEK_END`,
`O_RDONLY`): the tool compiles and runs a small C program that includes the
header, in a private directory (`mkdtemp` in `TMPDIR` if that is an absolute
path to a directory, else `/tmp`; mode 0700; deleted on exit and on `SIGHUP`,
`SIGINT` and `SIGTERM`), as `tools/sysconst.sh` asks the C compiler for the
constants of the library. `-D` needs a header, not `-i`. A macro that is not
defined or is a float, a string or a pointer is listed as not expressed.

A C name that is a word of the IMP72 grammar or one of the type names (`INT`,
`PRINT`, `IN`, `LONG`) is written `!name!`; the program writes it the same way.

**Unnamed bit fields.** An unnamed bit field is padding. Its width is computed
from numbers, enumerators, `sizeof` of a base type, of a type name defined
earlier in the header or of a pointer (`sizeof(long)`, `sizeof(time_t)`, with
the values of the machine that runs the tool), `==` and `!=` (musl writes the
padding of `struct timespec` as `int :8*(sizeof(time_t)-sizeof(long))*(__BYTE_ORDER==4321)`).
A width of 0 writes nothing. A width of whole bytes writes a member
`UCHAR PAD1[n]` (`PAD2`, ... in the same structure), so that `OFFSETOF` and
`SIZEOF` agree with C. A structure is not written when the width cannot be
computed or is not whole bytes, when the bit field is wider than its type, or
when the member before it may not end on a boundary of the type of the bit
field (an array, a structure, a smaller member): the layout cannot be known
without the C compiler's rules for bit fields.

**What is not written.** The tool lists these in a comment at the end of the
output, each with its reason, and writes nothing for them:

- functions with a structure or union argument or result, a `va_list`
  parameter, a `long double`, `_Complex`, `__int128` or `_FloatN` type, more than
  16 parameters, or a type name it has not seen declared;
- structures with a named bit field, a union member, a member named `_` (which IMP72 reads as an operator), a member of a type that cannot
  be expressed or of an incomplete structure, a flexible array member, an array
  whose length is not a number or an expression of numbers (`sizeof` is not
  evaluated there: the length depends on the target), a structure defined inside it,
  or a `packed` or `aligned` attribute (the layout would differ);
- enumerators whose value the tool cannot compute (a conditional expression, a
  `sizeof`);
- variables, function-like macros, and macros not named with `-D`.

A function the tool cannot declare is declared by hand or called as an undeclared function. The tool does not check that the program
uses a declared name right; the compiler does, as for any declaration.
`man imp-cimport` is the reference.

## Limits

- A function that is not declared is called with exactly the arguments given, each one `long`, as a fixed call: a variadic C function must be declared with `...`.
- At most 16 arguments, and 16 parameters in a declaration.
- A structure by value is not a type: it is not passed, returned or copied by `CCALL`.
- Structure layouts have no bit fields and no unions, and no `packed` or `aligned` attributes. The layout is what the program declares or `imp-cimport` writes from a header (which declares what it can express and lists the rest); the compiler reads no header. A union that is read in only one member is declared as that member's structure.
- A callback has at most 16 parameters and is not variadic. A function pointer
  declaration (`FNPTR`) has at most 15 types besides the function.
- A callback returns a word; a structure result or parameter is not a type.
- The link adds `-lm` when the C library's directory holds `libm.so` or
  `libm.a` (glibc; on OpenBSD `libm.so.N.M`), so `sqrt`, `pow` and `sin` can be declared, called and
  linked. Where the math functions are in the C library (musl, the BSDs, macOS)
  no second library is needed.
- The routines of `lib/*.iml` that call C by hand mask the `int` results.
