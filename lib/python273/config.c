/* Built-in module table for the statically embedded CPython 2.7.3 core.
 * These are upstream modules; optional extension modules can be added here
 * alongside their sources when the verification/decompiler needs them. */
#include "Python.h"

extern void PyMarshal_Init(void);
extern void initimp(void);
extern void initgc(void);
extern void init_ast(void);
extern void _PyWarnings_Init(void);
extern void init_codecs(void);
extern void init_sre(void);
extern void init_weakref(void);
extern void init_symtable(void);
extern void initerrno(void);
extern void initthread(void);
extern void initsignal(void);
extern void initzipimport(void);
#ifdef MS_WINDOWS
extern void initnt(void);
#else
extern void initposix(void);
#endif

extern void init_struct(void);
extern void init_collections(void);
extern void init_functools(void);
extern void inititertools(void);
extern void initoperator(void);
extern void initmath(void);
extern void initdatetime(void);
extern void inittime(void);
extern void initcStringIO(void);
extern void initbinascii(void);
extern void init_random(void);
extern void initcPickle(void);

extern void init_md5(void);
extern void init_sha(void);
extern void init_sha256(void);
extern void init_sha512(void);
extern void initunicodedata(void);
#ifdef MS_WINDOWS
extern void init_subprocess(void);
extern void initmsvcrt(void);
#else
extern void initfcntl(void);
extern void initselect(void);
#endif
extern void initarray(void);

struct _inittab _PyImport_Inittab[] = {
    {"_struct", init_struct},
    {"_collections", init_collections},
    {"_functools", init_functools},
    {"itertools", inititertools},
    {"operator", initoperator},
    {"math", initmath},
    {"datetime", initdatetime},
    {"time", inittime},
    {"cStringIO", initcStringIO},
    {"binascii", initbinascii},
    {"_random", init_random},
    {"cPickle", initcPickle},
    {"_md5", init_md5},
    {"_sha", init_sha},
    {"_sha256", init_sha256},
    {"_sha512", init_sha512},
    {"unicodedata", initunicodedata},
#ifdef MS_WINDOWS
    {"_subprocess", init_subprocess},
    {"msvcrt", initmsvcrt},
#else
    {"fcntl", initfcntl},
    {"select", initselect},
#endif
    {"array", initarray},
    {"marshal", PyMarshal_Init},
    {"imp", initimp},
    {"gc", initgc},
    {"_ast", init_ast},
    {"_warnings", _PyWarnings_Init},
    {"_codecs", init_codecs},
    {"_sre", init_sre},
    {"_weakref", init_weakref},
    {"_symtable", init_symtable},
    {"errno", initerrno},
    {"thread", initthread},
    {"signal", initsignal},
    {"zipimport", initzipimport},
#ifdef MS_WINDOWS
    {"nt", initnt},
#else
    {"posix", initposix},
#endif
    {"__main__", NULL},
    {"__builtin__", NULL},
    {"sys", NULL},
    {"exceptions", NULL},
    {NULL, NULL}
};
