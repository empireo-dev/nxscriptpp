#include "worker/tools/python_tools.h"
#include <Python.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using Bytes = std::vector<std::uint8_t>;
Bytes data(const std::string& text) { return {text.begin(), text.end()}; }
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void require(nxscriptpp::VerificationResult value, const char* message) {
    require(static_cast<bool>(value), message);
}
int main() {
    Py_FrozenFlag = 1; Py_IgnoreEnvironmentFlag = 1; Py_NoSiteFlag = 1; Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        nxscriptpp::PythonTools tools;
        const auto source = data("def add(a, b):\n    return a + b\nvalue = add(2, 3)\n");
        const auto original = tools.compile(source, "original.py");
        require(tools.verify(original, source), "identical logic failed verification");
        require(tools.verify(original, data("\n\n# extra source lines\ndef add(a, b):\n    return a + b\nvalue = add(2, 3)\n")), "debug changes failed verification");
        require(!tools.verify(original, data("def add(a, b):\n    return a - b\nvalue = add(2, 3)\n")), "changed nested operation accepted");
        require(!tools.verify(original, data("def add(a, b):\n    return a + b\nvalue = add(2, 4)\n")), "changed constant accepted");
        require(!tools.verify(original, data("def add(a, b):\n    return a + b\nother = add(2, 3)\n")), "changed global name accepted");
        // Reorder the original constant pool and adjust its LOAD_CONST indices.
        // Raw bytecode differs, but the resolved operations are unchanged.
        const char* setup =
            "import marshal, types\n"
            "c = compile('x = 1\\ny = 2\\n', '', 'exec', 0, True)\n"
            "b = bytearray(c.co_code)\n"
            "i = 0\n"
            "while i < len(b):\n"
            "    op = b[i]\n"
            "    if op == 100: b[i+1] = len(c.co_consts)-1-b[i+1]\n"
            "    i += 3 if op >= 90 else 1\n"
            "changed = types.CodeType(c.co_argcount,c.co_nlocals,c.co_stacksize,c.co_flags,str(b),tuple(reversed(c.co_consts)),c.co_names,c.co_varnames,c.co_filename,c.co_name,c.co_firstlineno,c.co_lnotab,c.co_freevars,c.co_cellvars)\n"
            "payload = marshal.dumps(changed, 2)\n";
        PyObject* globals = PyModule_GetDict(PyImport_AddModule("__main__"));
        PyObject* execution = PyRun_String(setup, Py_file_input, globals, globals);
        require(execution != nullptr, "constant-pool fixture failed");
        Py_DECREF(execution);
        PyObject* altered = PyDict_GetItemString(globals, "payload");
        const auto* raw = reinterpret_cast<const std::uint8_t*>(PyString_AS_STRING(altered));
        require(tools.verify(std::span(raw, static_cast<std::size_t>(PyString_GET_SIZE(altered))),
                             data("x = 1\ny = 2\n")), "constant-pool reordering rejected");
        const auto fallback = tools.decompile(original);
        require(tools.verify(original, fallback), "fallback failed native verification");
        bool failed = false;
        try { tools.compile(data("def broken(:\n"), "broken.py"); }
        catch (const std::runtime_error&) { failed = true; }
        require(failed, "invalid source accepted");
        std::cout << "Native compiler/verifier and embedded fallback checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; status = 1; }
    Py_Finalize();
    return status;
}
