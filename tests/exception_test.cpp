#include "worker/tools/python_tools.h"

#include <Python.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
Bytes bytes(const std::string& source) { return {source.begin(), source.end()}; }
struct Fixture { const char* name; const char* source; };
const Fixture fixtures[] = {
    {"for_join", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            a, b, c, mode = child
        except ValueError:
            a, b, c = child
            mode = 0
        trace.append((a, b, c, mode))
    return trace
)PY"},
    {"while_join", R"PY(def f(items):
    trace = []
    i = 0
    while i < len(items):
        try:
            a, b, c, mode = items[i]
        except ValueError:
            a, b, c = items[i]
            mode = 0
        trace.append((a, b, c, mode))
        i += 1
    return trace
)PY"},
    {"real_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            a, b, c, mode = child
        except ValueError:
            a, b, c = child
            mode = 0
        else:
            trace.append('success')
        trace.append((a, b, c, mode))
    return trace
)PY"},
    {"multiple", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            value = 1
        except IndexError:
            value = 2
        trace.append(value)
    return trace
)PY"},
    {"multiple_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            value = 1
        except IndexError:
            value = 2
        else:
            trace.append('success')
        trace.append(value)
    return trace
)PY"},
    {"independent_try", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            value = 1
        try:
            trace.append(value)
        except ValueError:
            trace.append('failed')
    return trace
)PY"},
    {"bare", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except:
            value = 1
        trace.append(value)
    return trace
)PY"},
    {"nested_handler_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            try:
                value = child[1]
            except IndexError:
                value = 2
        else:
            trace.append('success')
        trace.append(value)
    return trace
)PY"},
    {"continue_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            continue
        else:
            trace.append('success')
        trace.append(value)
    return trace
)PY"},
    {"return_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            return trace
        else:
            trace.append('success')
        trace.append(value)
    return trace
)PY"},
    {"break_else", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            value = child[0]
        except TypeError:
            break
        else:
            trace.append('success')
        trace.append(value)
    return trace
)PY"},
    {"finally", R"PY(def f(items):
    trace = []
    for child in items:
        try:
            try:
                value = child[0]
            except TypeError:
                value = 1
            trace.append(value)
        finally:
            trace.append('finally')
    return trace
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
        for (const auto& fixture : fixtures) {
            const auto original = python.compile(bytes(fixture.source), fixture.name);
            // decompile verifies internally too; this also checks the public
            // verification result, including unchanged instruction structure.
            const auto recovered = python.decompile(original);
            const auto result = python.verify(original, recovered);
            if (!result)
                throw std::runtime_error(std::string(fixture.name) + ": " + result.reason);
        }
        const auto original = python.compile(bytes(fixtures[0].source), "wrong-else");
        std::string wrong = fixtures[0].source;
        const std::string continuation = "        trace.append((a, b, c, mode))";
        wrong.replace(wrong.find(continuation), continuation.size(),
                      "        else:\n            trace.append((a, b, c, mode))");
        if (python.verify(original, bytes(wrong)))
            throw std::runtime_error("verifier accepted a continuation moved into else");
        std::cout << "12 exception-flow round trips and wrong-else rejection passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    Py_Finalize();
    return status;
}
