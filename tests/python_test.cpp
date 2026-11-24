#include "worker/tools/python_tools.h"
#include <Python.h>
#include <marshal.h>
#include <code.h>
#include "worker/tools/literal_compaction.h"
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
        std::string dictionary = "DATA = {\n";
        for (unsigned i = 0; i < 150; ++i)
            dictionary += std::to_string(i) + ": {b'name': b'item', b'pair': (1, 2)},\n";
        dictionary += "}\n";
        const auto dictionary_code = tools.compile(::data(dictionary), "large.py");
        require(tools.verify(dictionary_code, tools.decompile(dictionary_code)), "large dictionary failed verification");
        PyObject* dictionary_object = PyMarshal_ReadObjectFromString(
            reinterpret_cast<char*>(const_cast<std::uint8_t*>(dictionary_code.data())), dictionary_code.size());
        require(dictionary_object != nullptr, "loading native compaction fixture failed");
        {
            nxscriptpp::LiteralCompaction compact(dictionary_object);
            require(compact.get_changed(), "native helper did not compact dictionary");
            auto* shortened = reinterpret_cast<PyCodeObject*>(compact.get_code());
            require(PyString_GET_SIZE(shortened->co_code) < PyString_GET_SIZE(reinterpret_cast<PyCodeObject*>(dictionary_object)->co_code), "native compaction did not shorten bytecode");
            auto* marker = PyTuple_GET_ITEM(shortened->co_consts, PyTuple_GET_SIZE(shortened->co_consts)-1);
            const std::string token = PyString_AS_STRING(marker);
            const auto restored = compact.restore("DATA = b'" + token + "'\n");
            require(tools.verify(dictionary_code, ::data(restored)), "native expression rendering changed dictionary");
            bool missing = false;
            try { compact.restore("DATA = {}\n"); } catch (const std::runtime_error&) { missing = true; }
            require(missing, "missing native placeholder accepted");
            const auto quoted = compact.restore("# '" + token + "'\nDATA = '" + token + "'\n");
            require(quoted.starts_with("# '" + token + "'"), "restoration changed a comment");
        }
        // New placeholder indices can require EXTENDED_ARG even when the
        // original instruction stream used only narrow constant indices.
        auto* dict_code = reinterpret_cast<PyCodeObject*>(dictionary_object);
        PyObject* wide_pool = PyTuple_New(65536);
        require(wide_pool != nullptr, "wide pool allocation failed");
        for (Py_ssize_t i=0; i<65536; ++i) {
            auto* value = i<PyTuple_GET_SIZE(dict_code->co_consts) ? PyTuple_GET_ITEM(dict_code->co_consts,i) : Py_None;
            Py_INCREF(value); PyTuple_SET_ITEM(wide_pool,i,value);
        }
        PyObject* wide_code = reinterpret_cast<PyObject*>(PyCode_New(dict_code->co_argcount,dict_code->co_nlocals,
            dict_code->co_stacksize,dict_code->co_flags,dict_code->co_code,wide_pool,dict_code->co_names,
            dict_code->co_varnames,dict_code->co_freevars,dict_code->co_cellvars,dict_code->co_filename,
            dict_code->co_name,dict_code->co_firstlineno,dict_code->co_lnotab));
        require(wide_code != nullptr, "wide code creation failed");
        {
            nxscriptpp::LiteralCompaction compact(wide_code);
            const auto* code = reinterpret_cast<PyCodeObject*>(compact.get_code());
            require(compact.get_changed() && static_cast<unsigned char>(PyString_AS_STRING(code->co_code)[0])==145,
                    "wide placeholder did not use EXTENDED_ARG");
        }
        Py_DECREF(wide_code); Py_DECREF(wide_pool);
        Py_DECREF(dictionary_object);
        const auto check_large = [&](const std::string& source) {
            const auto payload = tools.compile(::data(source), "large.py");
            require(tools.verify(payload, tools.decompile(payload)), "native compaction flow fixture failed");
        };
        check_large("text = b'_nxscriptpp_literal_0_'\n" + dictionary);
        std::string indented;
        for (char c : dictionary) { if (indented.empty() || indented.back() == '\n') indented += "        "; indented += c; }
        check_large("def nested(flag):\n    if flag:\n" + indented + "        return DATA\n    return {}\n");
        std::string constructors = "DATA = [";
        for (unsigned i=0; i<100; ++i) constructors += "factory([1, 2], u'\\u2603'),";
        constructors += "]\n";
        check_large(constructors); // Names/calls are rendered, never executed.
        execution = PyRun_String(
            "import nxscriptpp_runtime as runtime\n"
            "saved_fallback = runtime.fallback_source\n"
            "def bad_candidate(code):\n"
            "    if any(isinstance(x,str) and x.startswith('_nxscriptpp_literal_') for x in code.co_consts): return 'DATA = {}\\n'\n"
            "    return saved_fallback(code)\n"
            "runtime.fallback_source = bad_candidate\n", Py_file_input, globals, globals);
        require(execution != nullptr, "candidate rejection fixture failed"); Py_DECREF(execution);
        require(tools.verify(dictionary_code, tools.decompile(dictionary_code)), "ordinary route did not recover bad native candidate");
        execution = PyRun_String(
            "def bad_candidate(code):\n"
            "    if any(isinstance(x,str) and x.startswith('_nxscriptpp_literal_') for x in code.co_consts): raise ValueError('forced compact failure')\n"
            "    return saved_fallback(code)\n"
            "runtime.fallback_source = bad_candidate\n", Py_file_input, globals, globals);
        require(execution != nullptr, "candidate exception fixture failed"); Py_DECREF(execution);
        require(tools.verify(dictionary_code, tools.decompile(dictionary_code)), "ordinary route did not recover native candidate error");
        execution = PyRun_String("runtime.fallback_source = saved_fallback\n", Py_file_input, globals, globals);
        require(execution != nullptr, "restoring backend failed"); Py_DECREF(execution);
        bool failed = false;
        try { tools.compile(data("def broken(:\n"), "broken.py"); }
        catch (const std::runtime_error&) { failed = true; }
        require(failed, "invalid source accepted");
        std::cout << "Native compiler/verifier and embedded fallback checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; status = 1; }
    Py_Finalize();
    return status;
}
