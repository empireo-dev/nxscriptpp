#include "worker/tools/python_tools.h"
#include "worker/tools/pycdc.h"
#include "worker/tools/marshal.h"
#include <Python.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
Bytes bytes(const std::string& text) { return {text.begin(), text.end()}; }
std::size_t tested = 0;
std::string check(nxscriptpp::PythonTools& python, nxscriptpp::Pycdc& pycdc,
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
    const auto fast = "# coding: utf-8\n" + pycdc.decompile(pyc);
    verify = python.verify(payload, bytes(fast));
    if (!verify) throw std::runtime_error("pycdc changed " + literal +
        (unicode_literals ? " (unicode_literals)" : "") + ": " + verify.reason +
        "\n" + fast);
    tested += 2;
    return fast;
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
        // Closures must preserve the value-stack tuple and keep defaults separate.
        for (const auto* source : {
            "def outer(a, b):\n    def inner(c=7):\n        return a - b + c\n    return inner\n",
            "def outer(x):\n    return lambda y=3: x + y\n",
            "def outer(a, b):\n    def first():\n        return a - b\n    def second():\n        return b - a\n    return first, second\n",
            "def outer(a):\n    def middle(b):\n        def inner(c=4):\n            return a + b + c\n        return inner\n    return middle\n"}) {
            const auto original = python.compile(bytes(source), "closure.py");
            Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
            pyc.insert(pyc.end(), original.begin(), original.end());
            const auto recovered = bytes(pycdc.decompile(pyc));
            const auto verified = python.verify(original, recovered);
            if (!verified) throw std::runtime_error(std::string("pycdc closure reconstruction failed: ") + verified.reason);
        }
        for (const auto* source : {
            "@decorate\nclass C(object):\n    value = 1\n",
            "@first\n@second\nclass C(Base):\n    def method(self):\n        return 3\n",
            "@factory(1, flag=2)\n@registry.second\nclass C(object):\n    value = 4\n",
            "def outer():\n    @decorate\n    class C(object):\n        value = 2\n    return C\n"}) {
            const auto original = python.compile(bytes(source), "decorators.py");
            Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
            pyc.insert(pyc.end(), original.begin(), original.end());
            const auto recovered = bytes(pycdc.decompile(pyc));
            const auto result = python.verify(original, recovered);
            if (!result) throw std::runtime_error(std::string("class decorator reconstruction failed: ") + result.reason);
        }
        for (const auto* source : {
            "def f(x):\n    if x == 1:\n        return 10\n    if x == 2:\n        return 20\n    return 30\n",
            "def f(x):\n    if x:\n        return first(x)\n    value = second(x)\n    return value\n",
            "def f(x):\n    while x:\n        result = step(x)\n        if result == 1:\n            return result\n        if result == 2:\n            return result\n        x -= 1\n    return 0\n"}) {
            const auto original = python.compile(bytes(source), "branch-return.py");
            Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
            pyc.insert(pyc.end(), original.begin(), original.end());
            const auto recovered = bytes(pycdc.decompile(pyc));
            const auto result = python.verify(original, recovered);
            if (!result) throw std::runtime_error(std::string("return branch reconstruction failed: ") + result.reason);
        }
        // Import levels belong to each instruction, not shared co_names entries.
        for (const auto* source : {
            "import package\nfrom package import value\n",
            "from __future__ import absolute_import\nimport package\nfrom package import value\n",
            "from . import sibling\n",
            "from .. import sibling as renamed\n",
            "from .package import first, second as renamed\n",
            "from ...package.module import value\n",
            "from .package import *\n",
            "from .. import *\n",
            "def outer():\n    from ..package import value as renamed\n    return renamed\n",
            "def outer():\n    global renamed\n    from .package import value as renamed\n    return renamed\n",
            "def outer():\n    from .package import value\n    def inner():\n        return value\n    return inner\n",
            "def outer():\n    from . import first, second as renamed\n    return first, renamed\n",
            "from .package import value\nfrom ..package import other\nfrom package import third\nimport package\n",
            "from __future__ import absolute_import\nfrom . import sibling\nfrom ..package import first, second as renamed\n"}) {
            const auto original = python.compile(bytes(source), "imports.py");
            Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
            pyc.insert(pyc.end(), original.begin(), original.end());
            const auto recovered = bytes(pycdc.decompile(pyc));
            const auto result = python.verify(original, recovered);
            if (!result) throw std::runtime_error(std::string("relative import reconstruction failed: ") +
                result.reason + "\n" + std::string(recovered.begin(), recovered.end()));
        }
        // A malformed block reconstruction used to abort in std::stack::top.
        // It must throw, and the same adapter must remain usable afterwards.
        const auto template_code = python.compile(bytes("value=1\n"), "bad-block.py");
        nxscriptpp::marshal::MarshalCode view(template_code);
        const auto bad_code = view.replace_strings({{view.get_codes().front().instructions,
            {113, 6, 0, 100, 0, 0, 83}}});
        Bytes bad_pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
        bad_pyc.insert(bad_pyc.end(), bad_code.begin(), bad_code.end());
        bool block_error = false;
        try { pycdc.decompile(bad_pyc); }
        catch (const std::runtime_error&) { block_error = true; }
        if (!block_error) throw std::runtime_error("invalid pycdc block construction did not throw");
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
        constexpr auto chinese = "\xe4\xb8\xad\xe6\x96\x87";
        for (bool future : {false, true}) {
            const auto source = check(python, pycdc, "b'\\n\\t\\xe4\\xb8\\xad\\xe6\\x96\\x87\\t\\r\\n'", future);
            if (source.find(std::string("'''\n\t") + chinese + "\t\\r\n'''") == std::string::npos ||
                source.find(std::string("\\n\\t") + chinese + "\\t\\r\\n'") == std::string::npos)
                throw std::runtime_error("pycdc did not render UTF-8 bytes and docstring tabs as text");
            const auto unicode = check(python, pycdc, "u'\\t\\u4e2d\\u6587'", future);
            if (unicode.find(std::string("'''\t") + chinese + "'''") == std::string::npos)
                throw std::runtime_error("pycdc did not render a Unicode docstring tab as text");
            const auto invalid = check(python, pycdc, "b'\\xe4\\xb8\\xad\\xed\\xa0\\x80'", future);
            if (invalid.find("\\xe4\\xb8\\xad\\xed\\xa0\\x80") == std::string::npos)
                throw std::runtime_error("pycdc did not keep invalid UTF-8 bytes escaped");
        }
        const auto surrogate_pattern = python.compile(bytes(
            "pattern = u'[\\ud800-\\udbff][\\udc00-\\udfff]'\n"), "surrogates.py");
        Bytes surrogate_pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
        surrogate_pyc.insert(surrogate_pyc.end(), surrogate_pattern.begin(), surrogate_pattern.end());
        const auto surrogate_source = pycdc.decompile(surrogate_pyc);
        if (surrogate_source.find("[\\ud800-\\udbff][\\udc00-\\udfff]") == std::string::npos ||
            !python.verify(surrogate_pattern, bytes(surrogate_source)))
            throw std::runtime_error("pycdc did not preserve lone surrogate escapes");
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
