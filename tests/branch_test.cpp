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
void check(nxscriptpp::PythonTools& python, nxscriptpp::Pycdc& pycdc,
           const std::string& name, const std::string& source)
{
    const auto original = python.compile(bytes(source), name);
    Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
    pyc.insert(pyc.end(), original.begin(), original.end());
    const auto recovered = pycdc.decompile(pyc);
    const auto result = python.verify(original, bytes(recovered));
    if (!result)
        throw std::runtime_error(name + ": " + result.reason + "\n" + recovered);
}
struct Fixture { const char* name; const char* source; };
const Fixture fixtures[] = {
    {"nested_elif", R"PY(def f(result, kind, record):
    if result == 0:
        if kind == 1:
            record(0)
    elif result == 1:
        if kind == 1:
            record(1)
    elif result == 2:
        return 2
    else:
        return 3
    record(4)
    return 4
)PY"},
    {"nested_no_return", R"PY(def f(a, b, c, record):
    if a:
        if b:
            record(1)
    elif c:
        if b:
            record(2)
    else:
        record(3)
    record(4)
)PY"},
    {"elif_in_loop", R"PY(def f(items, record):
    for result, kind in items:
        if result == 0:
            if kind == 1:
                record(0)
        elif result == 1:
            if kind == 1:
                record(1)
        elif result == 2:
            return 2
        else:
            return 3
        record(4)
    return 4
)PY"},
    {"elif_nested_return", R"PY(def f(a, b, c, record):
    if a:
        record(1)
    elif b:
        if c:
            return 2
        record(3)
        return 3
    else:
        return 4
    record(5)
    return 5
)PY"},
    {"elif_shared_tail", R"PY(def f(a, b, c, record):
    if a:
        record(1)
    elif b:
        if c:
            record(2)
    elif c:
        return 3
    record(4)
    return 4
)PY"},
};
} // namespace

int main()
{
    Py_FrozenFlag = 1;
    Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1;
    Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        nxscriptpp::PythonTools python;
        nxscriptpp::Pycdc pycdc;
        for (const auto& fixture : fixtures)
            check(python, pycdc, fixture.name, fixture.source);
        // Genuine Boolean short circuits must retain their polarity and edges.
        for (const auto* condition : {
            "a and b", "a or b", "not a and b", "a and not b",
            "not a or b", "a or not b", "not a and not b", "not a or not b",
            "a and b and c", "a or b or c", "(a or b) and c", "a and (b or c)"}) {
            check(python, pycdc, condition,
                  std::string("def f(a, b, c, record):\n    if ") + condition +
                  ":\n        record(1)\n    else:\n        record(2)\n    return 3\n");
        }
        for (const auto* condition : {"a and (b or c)", "a or b or c"}) {
            check(python, pycdc, std::string("while ") + condition,
                  std::string("def f(a, b, c, record):\n    while ") + condition +
                  ":\n        record(1)\n        a = b = c = False\n    return 2\n");
        }
        check(python, pycdc, "threaded-continue",
              "def f(targets, record):\n    for target in targets:\n"
              "        if not target or not target.is_valid_unit():\n            continue\n"
              "        record(target)\n");
        // A nested test is not interchangeable with OR, even with identical
        // arguments, constants and return values.
        const auto original = python.compile(bytes(
            "def f(a, b):\n    if a:\n        if b:\n            return 1\n    return 0\n"), "wrong-or");
        if (python.verify(original, bytes(
            "def f(a, b):\n    if a or b:\n        return 1\n    return 0\n")))
            throw std::runtime_error("verifier accepted nested conditions replaced by OR");
        std::cout << "20 branch round trips and wrong-OR rejection passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    Py_Finalize();
    return status;
}
