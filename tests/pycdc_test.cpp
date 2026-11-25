#include "worker/tools/python_tools.h"
#include "worker/tools/pycdc.h"
#include <Python.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
Bytes bytes(const std::string& value) { return {value.begin(), value.end()}; }
unsigned tested = 0;
void check(nxscriptpp::PythonTools& python, nxscriptpp::Pycdc& pycdc,
           const std::string& name, const std::string& source)
{
    const auto original = python.compile(bytes(source), name);
    Bytes pyc{3, 0xf3, 13, 10, 0, 0, 0, 0};
    pyc.insert(pyc.end(), original.begin(), original.end());
    const auto recovered = pycdc.decompile(pyc);
    const auto result = python.verify(original, bytes(recovered));
    if (!result) throw std::runtime_error(name + ": " + result.reason + "\n" + recovered);
    ++tested;
}
} // namespace

int main()
{
    Py_FrozenFlag = 1; Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1; Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        nxscriptpp::PythonTools python;
        nxscriptpp::Pycdc pycdc;
        for (const auto* expression : {
            "a and b", "a or b", "a and b and c", "a or b or c",
            "(a and b) or c", "a and (b or c)", "a or (b and c)", "(a or b) and c",
            "call(a and b)", "call(a and b, c or d)", "call(value=a or b)",
            "[a and b, c or d]", "(a and b, c or d)",
            "a and None", "a or None", "None and a", "None or a", "a and False",
            "a or 0", "a and 0L", "a or b''", "a and ()", "a and []", "a or {}",
            "a and 0.0", "a or 0j", "a and u''"})
            check(python, pycdc, expression,
                  std::string("def f(a,b,c,d,call):\n    return ") + expression + "\n");
        check(python, pycdc, "lambda closure", "def f(a,b):\n    return lambda: a and b\n");
        check(python, pycdc, "lambda expression", "f = lambda a,b: a or b\n");
        check(python, pycdc, "value assignment", "def f(a,b):\n    x = a and b\n    return x\n");
        check(python, pycdc, "yield value", "def f(a,b):\n    yield a or b\n");
        check(python, pycdc, "break 0", R"PY(def f(xs):
    value = None
    for x in xs:
        if x < 0:
            continue
        value = x
        break
    return value
)PY");
        check(python, pycdc, "break 1", R"PY(def f(xs):
    for x in xs:
        break
    else:
        return 0
    return 1
)PY");
        check(python, pycdc, "break 2", R"PY(def f(xs):
    for x in xs:
        for y in xs:
            break
    return 1
)PY");
        check(python, pycdc, "break 3", R"PY(def f(a):
    while a:
        a -= 1
        break
    return a
)PY");
        check(python, pycdc, "None lambda 0", R"PY(f = lambda: None
)PY");
        check(python, pycdc, "None lambda 1", R"PY(f = lambda a=3: None
)PY");
        check(python, pycdc, "None lambda 2", R"PY(def f(call):
    return call(lambda: None)
)PY");
        check(python, pycdc, "None lambda 3", R"PY(def f(a=lambda: None):
    return a
)PY");
        check(python, pycdc, "None lambda 4", R"PY(class C(object):
    f = staticmethod(lambda: None)
)PY");
        const auto original = python.compile(bytes("def f(a,b):\n    return a and b\n"), "wrong-operator");
        if (python.verify(original, bytes("def f(a,b):\n    return a or b\n")))
            throw std::runtime_error("verifier accepted a changed short-circuit operator");
        std::cout << tested << " pycdc tool round trips passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    Py_Finalize();
    return status;
}
