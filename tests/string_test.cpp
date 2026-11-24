#include "worker/tools/python_tools.h"
#include "worker/tools/pycdc.h"
#include <Python.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
Bytes bytes(const std::string& text) { return {text.begin(), text.end()}; }
std::size_t tested = 0;
void check(nxscriptpp::PythonTools& python, nxscriptpp::Pycdc& pycdc,
           const std::string& literal, bool unicode_literals) {
    const auto source = bytes(literal + "\n" +
        (unicode_literals ? "from __future__ import unicode_literals\n" : "") +
        "value = " + literal + "\n"
        "tuple_value = (" + literal + ", (" + literal + ",))\n"
        "def function():\n    " + literal + "\n    return " + literal + "\n"
        "class C:\n    " + literal + "\n"
        "    def method(self):\n        " + literal + "\n        return " + literal + "\n"
        "def outer():\n    " + literal + "\n"
        "    def inner():\n        " + literal + "\n        return " + literal + "\n"
        "    return inner\n");
    const auto payload = python.compile(source, "strings.py");
    auto fallback = python.decompile(payload);
    auto verify = python.verify(payload, fallback);
    if (!verify) throw std::runtime_error("uncompyle6 changed " + literal +
        (unicode_literals ? " (unicode_literals)" : "") + ": " + verify.reason +
        "\n" + std::string(fallback.begin(), fallback.end()));
    // The adapter consumes a complete stock Python 2.7 .pyc.
    Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
    pyc.insert(pyc.end(), payload.begin(), payload.end());
    const auto fast = bytes("# coding: utf-8\n" + pycdc.decompile(pyc));
    verify = python.verify(payload, fast);
    if (!verify) throw std::runtime_error("pycdc changed " + literal +
        (unicode_literals ? " (unicode_literals)" : "") + ": " + verify.reason +
        "\n" + std::string(fast.begin(), fast.end()));
    tested += 2;
}
}

int main() {
    Py_FrozenFlag = 1; Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1; Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        nxscriptpp::PythonTools python;
        nxscriptpp::Pycdc pycdc;
        const std::vector<std::string> contents{
            "", "identifier", "one line", "\\tleading\\tand trailing\\t",
            "\\n\\n  first\\n\\tsecond\\n   third  \\n\\n", "a\\rb\\r\\n c\\nd",
            "\\r", "\\r\\n", "\\n", "\\n    x\\n        y\\n    ",
            "'single' and \\\"double\\\"", "''' and \\\"\\\"\\\"",
            "\\\\n\\\\t\\\\r\\\\x00", "trailing\\\\", "\\\\\\\\server\\\\path",
            "\\x00\\x01\\x07\\x08\\x0b\\x0c\\x1f\\x7f",
            "\\x80\\x85\\xa0\\xff", "caf\\xc3\\xa9"
        };
        for (const auto& content : contents)
            for (const auto* prefix : {"b", "u"})
                for (bool future : {false, true}) {
                    // Escape single quotes for the fixture's enclosing quote.
                    std::string escaped;
                    for (char c : content) { if (c == '\'') escaped += '\\'; escaped += c; }
                    check(python, pycdc, std::string(prefix) + "'" + escaped + "'", future);
                }
        for (const auto* content : {"u'\\u00e9\\u2603\\U0001f642'", "u'\\ud800\\udfff'",
                                    "u'\\u2028\\u2029\\ufeff'"})
            for (bool future : {false, true}) check(python, pycdc, content, future);
        // Full byte range; no source character is trusted to survive formatting.
        std::string all_bytes = "b'";
        const char* hex = "0123456789abcdef";
        for (unsigned i = 0; i < 256; ++i) {
            all_bytes += "\\x"; all_bytes += hex[i >> 4]; all_bytes += hex[i & 15];
        }
        all_bytes += "'";
        for (bool future : {false, true}) check(python, pycdc, all_bytes, future);
        std::cout << tested << " string/docstring round trips passed through both decompilers\n";
    } catch (const std::exception& error) {
        if (PyErr_Occurred()) PyErr_Print();
        std::cerr << error.what() << '\n'; status = 1;
    }
    Py_Finalize();
    return status;
}
