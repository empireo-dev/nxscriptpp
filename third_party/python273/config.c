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

struct _inittab _PyImport_Inittab[] = {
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
