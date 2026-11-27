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

void check_scoped_selection()
{
    using namespace nxscriptpp;
    PycdcAlternatives alternatives;
    alternatives.folded = true;
    PycdcLayoutMisses misses;
    misses[1] = {5, 3, "first"};
    const bool accepted = try_scoped_pycdc_layouts(alternatives, misses,
        [](PycdcLayout base, std::span<const PycdcScopeLayout> scopes, VerificationMiss& rejected) {
            if (base != PycdcLayout::folded || scopes.empty() || scopes.front().first_line != 5 ||
                scopes.front().layout != PycdcLayout::structured)
                throw std::runtime_error("Unexpected scoped layout for first function");
            if (scopes.size() == 1) {
                rejected = {9, 3, "second"};
                return false;
            }
            return scopes.back().first_line == 9 &&
                scopes.back().layout == PycdcLayout::structured;
        });
    if (!accepted)
        throw std::runtime_error("A compiling layout did not reuse alternatives from a syntax error");
}
} // namespace

int main()
{
    Py_FrozenFlag = 1; Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1; Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        check_scoped_selection();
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
        check(python, pycdc, "exception handler_return", R"PY(def f(call):
    try:
        call()
    except ValueError:
        return 0
    except Exception:
        x=1
    return 2
)PY");
        check(python, pycdc, "exception handler_raise", R"PY(def f(call):
    try:
        call()
    except ValueError:
        raise TypeError("bad")
    except Exception:
        return 1
    return 2
)PY");
        check(python, pycdc, "exception handler_else", R"PY(def f(call):
    try:
        call()
    except ValueError:
        return 0
    except Exception:
        return 1
    else:
        call(3)
    return 2
)PY");
        check(python, pycdc, "exception bare_handler", R"PY(def f(call):
    try:
        call()
    except:
        return 1
    return 2
)PY");
        check(python, pycdc, "exception nested", R"PY(def f(call):
    try:
        call()
    except ValueError:
        try:
            call(1)
        except TypeError:
            return 3
        return 1
    return 2
)PY");
        check(python, pycdc, "exception finally", R"PY(def f(call):
    try:
        call()
    except ValueError:
        return 1
    finally:
        call(2)
    return 3
)PY");
        check(python, pycdc, "nested try terminal handler", R"PY(def nested_try_return(call):
    try:
        result = call(0)
    except KeyError:
        try:
            return call(1)
        except TypeError:
            return call(2)
    return result()
)PY");
        check(python, pycdc, "generator 0", R"PY(def f(xs,a,call):
    return (x*x for x in xs)
)PY");
        check(python, pycdc, "generator 1", R"PY(def f(xs,a,call):
    return sum(x*x for x in xs)
)PY");
        check(python, pycdc, "generator 2", R"PY(def f(xs,a,call):
    return sum(x for x in xs if x)
)PY");
        check(python, pycdc, "generator 3", R"PY(def f(xs,a,call):
    return sum(x for x in xs if not x)
)PY");
        check(python, pycdc, "generator 4", R"PY(def f(xs,a,call):
    return sum(x for x in xs if x if x>1)
)PY");
        check(python, pycdc, "generator 5", R"PY(def f(xs,a,call):
    return sum(x*y for x,y in xs)
)PY");
        check(python, pycdc, "generator 6", R"PY(def f(xs,a,call):
    return sum(x*y for x in xs for y in xs)
)PY");
        check(python, pycdc, "generator 7", R"PY(def f(xs,a,call):
    return sum(x*a for x in xs)
)PY");
        check(python, pycdc, "generator 9", R"PY(def f(xs,a,call):
    return sum(y for x in xs if x for y in xs if y)
)PY");
        check(python, pycdc, "generator 10", R"PY(def f(xs,a,call):
    return call((x for x in xs), a)
)PY");
        check(python, pycdc, "generator 11", R"PY(def f(xs,a,call):
    return call(value=(x for x in xs))
)PY");
        check(python, pycdc, "generator 12", R"PY(def f(xs,a,call):
    return sum(y for y in (x for x in xs))
)PY");
        check(python, pycdc, "generator 13", R"PY(def f(xs,a,call):
    return (call(x) for x in call(xs))
)PY");
        check(python, pycdc, "generator None body", R"PY(def f(xs,a):
    return (None for x in xs)
)PY");
        check(python, pycdc, "generator None iterable", R"PY(def f(xs,a):
    return (x for x in None)
)PY");
        check(python, pycdc, "generator Boolean body", R"PY(def f(xs,a):
    return (x or a for x in xs)
)PY");
        check(python, pycdc, "power grouping", R"PY(def f(a,b,c,d,e,xs,ys):
    return (a ** b) ** c
)PY");
        check(python, pycdc, "nested comparisons", R"PY(def f(a,b,c,d,e,xs,ys):
    return (a<b) == (c<d)
)PY");
        check(python, pycdc, "postfix receivers", R"PY(def f(a,b,c):
    return (a or b)(c), (a+b)[c], (a<b)[c]
)PY");
        check(python, pycdc, "stacked function decorators", R"PY(@a
@b(c)
def f(x=1):
    return x
)PY");
        check(python, pycdc, "decorated closure", R"PY(def outer(a):
    @a
    def inner(x):
        return x+a
    return inner
)PY");
        check(python, pycdc, "extended slices", R"PY(def f(a,b,c,d,e,xs,ys):
    return a[b:c,d:e]
)PY");
        check(python, pycdc, "zero-target unpack", R"PY([] = xs
)PY");
        check(python, pycdc, "zero-target loop", R"PY(def f(xs):
    for [] in xs:
        call()
)PY");
        check(python, pycdc, "attribute loop target", R"PY(def f(xs,a):
    for a.x in xs:
        call(a.x)
)PY");
        check(python, pycdc, "global loop target", R"PY(def f(xs):
    global x
    for x in xs:
        call(x)
)PY");
        check(python, pycdc, "mixed loop unpack", R"PY(def f(a, xs):
    for x, a.y in xs:
        call(x,a.y)
)PY");
        check(python, pycdc, "slice loop target", R"PY(def f(xs,a):
    for a[:] in xs:
        call(a)
)PY");
        check(python, pycdc, "indexed with target", R"PY(def f(a,b):
    with a as b[0]:
        return b[0]
)PY");
        check(python, pycdc, "unpacked with target", R"PY(def f(a):
    with a as (x,y):
        return x,y
)PY");
        check(python, pycdc, "global with target", R"PY(def f(a):
    global target
    with a as target:
        return target
)PY");
        check(python, pycdc, "conjunctive list filter", R"PY(def f(a,b,c,d,e,xs,ys):
    return [x for x in xs if x and a]
)PY");
        check(python, pycdc, "successive list filters", R"PY(def f(a,b,c,d,e,xs,ys):
    return [x for x in xs if x if a]
)PY");
        check(python, pycdc, "list disjunction filter", R"PY(def f(a,b,c,d,e,xs,ys):
    return [x for x in xs if x or a]
)PY");
        check(python, pycdc, "generator disjunction filter", R"PY(def f(a,b,c,d,e,xs,ys):
    return (x for x in xs if x or a)
)PY");
        check(python, pycdc, "nested set comprehension", R"PY(def f(a,b,c,d,e,xs,ys):
    return {x+y for x in xs for y in ys if y}
)PY");
        check(python, pycdc, "dict comprehension order and nested filter", R"PY(def f(xs,ys,k,v):
    return {k(x,y):v(x,y) for x in xs for y in ys if x or y}
)PY");
        check(python, pycdc, "except bind", R"PY(def f(a):
    try: a()
    except ValueError as err: return err
    except TypeError: return 2
)PY");
        check(python, pycdc, "except attr bind", R"PY(def f(a):
    try: call()
    except TypeError as a.x: return a.x
)PY");
        check(python, pycdc, "nested unpack", R"PY(def f(xs):
    x,(y,z),w=xs
    return x,y,z,w
)PY");
        check(python, pycdc, "nested gen unpack", R"PY(def f(xs):
    return (y for x,(y,z) in xs)
)PY");
        check(python, pycdc, "nested map unpack", R"PY(def f(xs):
    return {x:y for x,(y,z) in xs}
)PY");
        check(python, pycdc, "empty nested unpack", R"PY(def f(xs):
    (x,[])=xs
    return x
)PY");
        check(python, pycdc, "conditional lambda", R"PY(f=lambda x: x[1] if len(x) > 1 else x[0]
)PY");
        check(python, pycdc, "conditional lambda default", R"PY(def f(camp=lambda x: x[1] if len(x)>1 else x[0]):
    return camp
)PY");
        check(python, pycdc, "conditional lambda nested", R"PY(f = lambda a,b,c,d,e: a if b else c if d else e
)PY");
        check(python, pycdc, "gen ternary", R"PY(def f(xs):
    return (x if isinstance(x, tuple) else [x] for x in xs)
)PY");
        check(python, pycdc, "dict ternary", R"PY(def f(xs, condition):
    return {x: x if condition else None for x in xs}
)PY");
        check(python, pycdc, "list ternary", R"PY(def f(xs, condition):
    return [x if condition else None for x in xs]
)PY");
        check(python, pycdc, "chain value", R"PY(def f(a,b,c,d):
    return a() < b() <= c() != d()
)PY");
        check(python, pycdc, "chain if", R"PY(def f(a,b,c):
    if a<b<c: call(a)
    return c
)PY");
        check(python, pycdc, "chain call", R"PY(def f(a,b,c):
    return call(0, a < b < c, 1)
)PY");
        check(python, pycdc, "early gen return", R"PY(def f(xs):
    for x in xs:
        if x is None: return
        yield x
)PY");
        check(python, pycdc, "early gen return except", R"PY(def f(xs):
    try: x=next(xs)
    except StopIteration: return
    yield x
)PY");
        check(python, pycdc, "conditional operand", R"PY(def f(a,b,c,d):
    return (a if b else c) * d
)PY");
        check(python, pycdc, "conditional unary", R"PY(def f(a,b,c):
    return -(a if b else c)
)PY");
        check(python, pycdc, "for else tail test", R"PY(def f(xs):
    for x in xs:
        if x: break
    else:
        other()
)PY");
        check(python, pycdc, "for else tail action", R"PY(def f(xs):
    for x in xs:
        if x:
            action(x)
            break
    else:
        other()
    done()
)PY");
        check(python, pycdc, "while else natural", R"PY(def f(a,b):
    while a():
        b()
    else:
        done()
)PY");
        check(python, pycdc, "while else break", R"PY(def f(a,b):
    while a():
        if b(): break
    else:
        done()
)PY");
        check(python, pycdc, "assert compound", R"PY(def f(a,b,c):
    assert a and b,c
    return 2
)PY");
        check(python, pycdc, "assoc sub", R"PY(def f(a,b,c,d):
    return a-(b-c), a+(b+c), a*(b*c), a//(b%c), a << (b >> c)
)PY");
        check(python, pycdc, "precedence mod", R"PY(def f(a,b,c):
    return a % (b * c), (a%b)*c
)PY");
        check(python, pycdc, "unary attr", R"PY(def f(a):
    return (-a).real, (~a).answer
)PY");
        check(python, pycdc, "int attr", R"PY(def f():
    return (1).real
)PY");
        check(python, pycdc, "print none", R"PY(def f():
    print None
    print 1,None
)PY");
        check(python, pycdc, "print stream none", R"PY(def f():
    print >> None, 1
)PY");
        check(python, pycdc, "print empty lines", R"PY(def f(stream):
    print
    print >> stream
    print None,
)PY");
        check(python, pycdc, "class meta assignment", R"PY(__module__ = __name__
value = 1
)PY");
        check(python, pycdc, "qualname assignment", R"PY(__qualname__ = "custom"
value = 1
)PY");
        check(python, pycdc, "qualname class py2", R"PY(class C:
    __qualname__ = "user attribute"
)PY");
        check(python, pycdc, "dict temp store", R"PY(def f(v,k):
    {}[k()] = v()
)PY");
        check(python, pycdc, "dict temp store nonempty", R"PY(def f(v,k,x):
    {x(): 0}[k()] = v()
)PY");
        check(python, pycdc, "exec scope", R"PY(def f(code,ns):
    exec code in None, ns
)PY");
        check(python, pycdc, "exec three scopes", R"PY(def f(code,g,l):
    exec code in g, l
    exec code in None, l
)PY");
        check(python, pycdc, "yield expr resume", R"PY(def f():
    x = (yield 2)
    yield x
)PY");
        check(python, pycdc, "yield functionarg", R"PY(def f(call):
    call((yield 2))
)PY");
        check(python, pycdc, "lambda print yield", R"PY(f=lambda: (yield 1)
)PY");
        check(python, pycdc, "ordinary yield", R"PY(def f():
    yield None
    yield 3
)PY");
        check(python, pycdc, "unpack extended slice target", R"PY(def f(a,xs):
    a[1:3], x=xs
    return x
)PY");
        check(python, pycdc, "unpack multiple slice targets", R"PY(def f(a,xs):
    a[:], (a[1:], a[:3]) = xs
    return a
)PY");
        check(python, pycdc, "lambda variadic positional", R"PY(def f(call):
    return call(lambda *args: args)
)PY");
        check(python, pycdc, "lambda variadic keywords", R"PY(def f(call):
    return call(lambda **kw: kw)
)PY");
        check(python, pycdc, "lambda variadic mixed", R"PY(def f(call):
    return call(lambda a=1, *args, **kw: (a,args,kw))
)PY");
        check(python, pycdc, "ternary with or arm", R"PY(def f(a,b,c,d):
    x = (a or b) if c else d
    return x
)PY");
        check(python, pycdc, "ternary with and arm", R"PY(def f(a,b,c,d):
    x = (a and b) if c else d
    return x
)PY");
        check(python, pycdc, "ternary with two bool arms", R"PY(def f(a,b,c,d,e):
    x = (a or b) if c else (d and e)
    return x
)PY");
        check(python, pycdc, "outer short circuit around ternary", R"PY(def f(a,b,c,d):
    x = a or (b if c else d)
    return x
)PY");
        check(python, pycdc, "raising nested", R"PY(def f(a,b,c):
    if a:
        if b: raise Exception()
    return c
)PY");
        check(python, pycdc, "raising nested follow", R"PY(def f(a,b,c):
    if a:
        if b: raise Exception()
        c()
    return c
)PY");
        check(python, pycdc, "ifraise else", R"PY(def f(a,b):
    if a: raise ValueError()
    else: b()
    return 2
)PY");
        check(python, pycdc, "tuple params defaults", R"PY(def f(a,(x,(y,z))=(1,(2,3))):
    return x,y,z,a
)PY");
        check(python, pycdc, "tuple params expression lambda", R"PY(def f(call):
    return call(lambda (x,y): x+y)
)PY");
        check(python, pycdc, "tuple params capture", R"PY(def f((a,b)):
    def inner(): return a
    return inner
)PY");
        check(python, pycdc, "ternary left bool", R"PY(def f(a,b,c,d):
    x = (a if c else b) or d
    return x
)PY");
        check(python, pycdc, "ternary both tests", R"PY(def f(a,b,c,d,e):
    if (a if c else b) and d:
        return e
)PY");
        check(python, pycdc, "negated compound condition", R"PY(def f(a,b):
    if not (a and b): return 1
    return 2
)PY");
        check(python, pycdc, "negated disjunction condition", R"PY(def f(a,b):
    if not (a or b): return 1
    return 2
)PY");
        check(python, pycdc, "negated ternary condition", R"PY(def f(a,b,c,d):
    x = c if not (a or b) else d
    return x
)PY");
        check(python, pycdc, "dotted package", R"PY(import a.b.c
)PY");
        check(python, pycdc, "dotted alias same package", R"PY(import a.b.c as a
)PY");
        check(python, pycdc, "dotted alias different", R"PY(def f():
    import a.b.c as d
    return d
)PY");
        check(python, pycdc, "ordinary and aliased imports", R"PY(import a.b, a.c as a, a.d as d
)PY");
        check(python, pycdc, "nested try continue", R"PY(def f(xs):
    for x in xs:
        try:
            if x: continue
        except Exception:
            pass
)PY");
        check(python, pycdc, "try at loop tail", R"PY(def f(xs,g,h):
    for x in xs:
        try:
            g(x)
        except TypeError:
            h(x)
)PY");
        check(python, pycdc, "try at while tail", R"PY(def f(g,h):
    while g():
        try:
            g()
        except TypeError:
            h()
)PY");
        check(python, pycdc, "try nohandler body", R"PY(def f(xs):
    for x in xs:
        try:
            x()
        except:
            pass
)PY");
        check(python, pycdc, "try two typed", R"PY(def f(xs):
    for x in xs:
        try:
            x()
        except OSError:
            a()
        except TypeError:
            b()
)PY");
        check(python, pycdc, "try multiple bare", R"PY(def f(xs):
    for x in xs:
        try:
            x()
        except OSError:
            a()
        except:
            b()
)PY");
        check(python, pycdc, "ternary return or", R"PY(def f(a,b,c,d):
    return (a or b) if c else d
)PY");
        check(python, pycdc, "ternary return both", R"PY(def f(a,b,c,d,e):
    return (a or b) if c else (d and e)
)PY");
        check(python, pycdc, "ternary lambda or", R"PY(f=lambda a,b,c,d: (a or b) if c else d
)PY");
        check(python, pycdc, "inner for sibling guard", R"PY(def f(xs,ys):
    for x in xs:
        if x:
            val=None
            for y in ys:
                if y == x:
                    val=get(y)
                    if val is not None:
                        setval(y,val)
            if val is not None:
                put(x,val)
    return True
)PY");
        check(python, pycdc, "assert nested", R"PY(def f(a,b,c):
    assert a and (b or c)
    return 2
)PY");
        check(python, pycdc, "assert nested message", R"PY(def f(a,b,c,d):
    assert a() and (b() or c()), d()
    return 2
)PY");
        check(python, pycdc, "ternary outer jump", R"PY(def f(a,b,c,d,e):
    x = (a if c else b) if d else e
    return x
)PY");
        check(python, pycdc, "ternary in argument", R"PY(def f(call,a,b,c,d,e):
    return call((a if c else b) if d else e)
)PY");
        check(python, pycdc, "swap two locals", R"PY(def f(a,b):
    a,b=b,a
    return a,b
)PY");
        check(python, pycdc, "rotate three locals", R"PY(def f(a,b,c):
    a,b,c=c,a,b
    return a,b,c
)PY");
        check(python, pycdc, "swap attributes", R"PY(def f(a):
    a.x,a.y=a.y,a.x
)PY");
        check(python, pycdc, "unpack to temp rhs", R"PY(def f(p):
    [x,y]=v()
    p[x],p[y]=y,x
    return p
)PY");
        check(python, pycdc, "calls in rhs", R"PY(def f(g,h):
    a,b=g(),h()
    return a,b
)PY");
        check(python, pycdc, "two nested returns", R"PY(def f(x,g):
    if x:
        if g(): return x
    else: g()
    return 2
)PY");
        check(python, pycdc, "nested return with outer value", R"PY(def f(a,b,g):
    if a:
        if b: return g()
    else:
        v=g()
    return v
)PY");
        check(python, pycdc, "absolute exit bare except", R"PY(def f(a,g,h):
    if a:
        try: g()
        except: h()
    return 2
)PY");
        check(python, pycdc, "absolute exit typed except", R"PY(def f(a,g,h):
    if a:
        try: g()
        except ValueError: h()
    return 2
)PY");
        check(python, pycdc, "absolute exit two handlers", R"PY(def f(a,g,h):
    if a:
        try: g()
        except ValueError: h()
        except TypeError: h(a)
    return 2
)PY");
        check(python, pycdc, "ternary false nested", R"PY(def f(a,b,c,d,e):
    x = a if d else (b if c else e)
    return x
)PY");
        check(python, pycdc, "ternary false call", R"PY(def f(call,a,b,c,d,e):
    return call(a if d else (b if c else e))
)PY");
        check(python, pycdc, "conditional statement elif", R"PY(def f(a,b,c):
    if a: x=1
    elif b: x=2
    else: x=c
    return x
)PY");
        check(python, pycdc, "for else first if", R"PY(def f(xs,g,h):
    for x in xs:
        g(x)
    else:
        if h(): g(None)
)PY");
        check(python, pycdc, "while else first if", R"PY(def f(g,h):
    while g():
        h()
    else:
        if h(): g()
)PY");
        check(python, pycdc, "empty bare else", R"PY(def f(g,h):
    try: g()
    except: pass
    else: h()
    return 2
)PY");
        check(python, pycdc, "try else first if", R"PY(def f(a,b,c):
    try:
        a()
    except ValueError:
        b()
    else:
        if c(): b()
)PY");
        check(python, pycdc, "try else multihandler", R"PY(def f(a,b,c):
    try: a()
    except ValueError: b()
    except: c()
    else: b(4)
    return 2
)PY");
        check(python, pycdc, "nested handlers else", R"PY(def f(a,b,c):
    try: a()
    except ValueError:
        if b(): return 1
        if c(): return 2
    else: return 3
    return 4
)PY");
        check(python, pycdc, "one conditional handler else", R"PY(def f(a,b):
    try: a()
    except ValueError:
        if b(): return 1
    else: a(2)
    return 4
)PY");
        check(python, pycdc, "bool value in else call", R"PY(def f(x,a,g):
    if x: g(x)
    else: g(a and 1 or 0)
)PY");
        check(python, pycdc, "bool value in else tuple", R"PY(def f(x,a,g):
    if x: g(x)
    else: g((3,a and 1 or 0,4))
)PY");
        check(python, pycdc, "bool value in else ternary", R"PY(def f(x,a,g):
    if x: g(x)
    else: g(1 if a else 0)
)PY");
        check(python, pycdc, "gen or and", R"PY(def f(xs,a,b,c):
    return (x for x in xs if a(x) or (b(x) and c(x)))
)PY");
        check(python, pycdc, "list or and filter", R"PY(def f(xs,a,b,c):
    return [x for x in xs if a(x) or (b(x) and c(x))]
)PY");
        check(python, pycdc, "dict or and filter", R"PY(def f(xs,a,b,c):
    return {x:x for x in xs if a(x) or (b(x) and c(x))}
)PY");
        check(python, pycdc, "gen bool value", R"PY(def f(xs):
    return (x.isspace() and x or " " for x in xs)
)PY");
        check(python, pycdc, "gen inverted bool value", R"PY(def f(xs,a,b):
    return (a(x) or x and b(x) for x in xs)
)PY");
        check(python, pycdc, "list bool value", R"PY(def f(xs,a,b):
    return [a(x) and x or b(x) for x in xs]
)PY");
        check(python, pycdc, "gen and or", R"PY(def f(xs,a,b,c):
    return (x for x in xs if (a(x) and b(x)) or c(x))
)PY");
        check(python, pycdc, "gen mixed disjunction", R"PY(def f(xs,a,b,c,d,e):
    return (x for x in xs if (a(x) and b(x)) or (c(x) and (d(x) or e(x))))
)PY");
        check(python, pycdc, "list mixed disjunction", R"PY(def f(xs,a,b,c,d,e):
    return [x for x in xs if (a(x) and b(x)) or (c(x) and (d(x) or e(x)))]
)PY");
        check(python, pycdc, "loop shared if join", R"PY(def f(x,a,b,g):
    while x:
        if a():
            if b(): yield x
        x=g(x)
)PY");
        check(python, pycdc, "loop shared if next", R"PY(def f(x,a,b,g):
    while x:
        if a():
            if b(): g(x)
        x=g(x)
    return x
)PY");
        check(python, pycdc, "shared if return", R"PY(def f(a,b,g):
    if a:
        if b: g(a)
    return g(b)
)PY");
        check(python, pycdc, "module global store", R"PY(global setting
setting = 2
)PY");
        check(python, pycdc, "class global store", R"PY(class C:
    global setting
    setting = 2
    x=setting
)PY");
        check(python, pycdc, "module global import", R"PY(global a
import m as a
)PY");
        check(python, pycdc, "namespace doc future", R"PY('''doc'''
from __future__ import division
global setting
setting=1/2
)PY");
        check(python, pycdc, "namespace global read", R"PY(class C:
    global value
    y = value
)PY");
        check(python, pycdc, "lambda else none", R"PY(def f(a,g):
    return lambda: g() if a else None
)PY");
        check(python, pycdc, "lambda true none", R"PY(def f(a,g):
    return lambda: None if a else g()
)PY");
        check(python, pycdc, "dict else call", R"PY(def f(a,b,c,g):
    if a(): g()
    else: x={"k": str(b()) if c() else ""}
)PY");
        check(python, pycdc, "dict else scalar", R"PY(def f(a,b,c,g):
    if a(): g()
    else: x={"k": 2 if c() else 0}
)PY");
        check(python, pycdc, "dict else arg", R"PY(def f(a,b,c,g):
    if a(): g()
    else: g({"k": str(b()) if c() else ""})
)PY");
        check(python, pycdc, "chain in conditional arm", R"PY(def f(a,x,b,flag):
    ok = a <= x <= b if flag else False
    return ok
)PY");
        check(python, pycdc, "chain test conditional outer", R"PY(def f(a,x,b,flag,g):
    if flag:
        ok = a <= x <= b if a else False
        return g(ok)
    return g(2)
)PY");
        check(python, pycdc, "mixed test 1", R"PY(def f(a,b,c,d,g):
    if (a() and b()) or (c() and d()):
        g()
    return 1
)PY");
        check(python, pycdc, "mixed test 2", R"PY(def f(a,b,c,d,e,g):
    if a() or (b() and (c() or d()) and e()):
        g()
    return 1
)PY");
        check(python, pycdc, "mixed test 3", R"PY(def f(a,b,c,d,e,g):
    if not ((a() or b()) and (c() or d())) or e():
        g()
    return 1
)PY");
        check(python, pycdc, "mixed test 4", R"PY(def f(a,b,c,d,e,g):
    if (a() and b()) or (c() and (d() or e())):
        g()
    else: g(2)
    return 1
)PY");
        check(python, pycdc, "nested comp two success targets", R"PY(def f(xs,a,b,c,d,e):
    return (x for x in xs if a(x) or (b(x) and (c(x) or d(x)) and e(x)))
)PY");
        check(python, pycdc, "generator independent span", R"PY(def f(xs,a,b,c,d):
    return [x for x in xs if (a(x) or b(x)) and (c(x) or d(x))]
)PY");
        check(python, pycdc, "map filter success targets", R"PY(def f(xs,a,b,c,d,e):
    return {x:x for x in xs if a(x) or (b(x) and (c(x) or d(x)) and e(x))}
)PY");
        check(python, pycdc, "assert nested guard same exit", R"PY(def f(a,b,c):
    if a:
        assert b or c
    return 2
)PY");
        check(python, pycdc, "loop guarded continue", R"PY(def f(xs, mode, a,b,c,d,g,h):
    for x in xs:
        if a(x): continue
        if mode:
            if b(x):
                v=c(x)
                if v and not d(v):
                    h(x)
                    continue
        g(x)
)PY");
        check(python, pycdc, "loop positive with continue", R"PY(def f(xs,a,b,c,g):
    for x in xs:
        if a(x): continue
        if b(x):
            if c(x):
                g(x)
                continue
        g(None)
    return 1
)PY");
        check(python, pycdc, "raise after handler test", R"PY(def f(a,b,c):
    try: a()
    except KeyError:
        if b(): c()
        raise ValueError
    return 2
)PY");
        check(python, pycdc, "loop conditional raise", R"PY(def f(xs,a,b,g):
    for x in xs:
        try:
            g(x)
        except (KeyError, ValueError):
            if a(x): raise
            if b(x): g(x)
            g(None)
    return 3
)PY");
        check(python, pycdc, "decision returns handler", R"PY(def f(xs,a,b,g):
    for x in xs:
        try:
            if a(x): return g(x)
        except (KeyError, ValueError):
            if b(x): raise
            if a(x): g(x)
            g(None)
    return 3
)PY");
        check(python, pycdc, "finally after inner try", R"PY(def f(a,b,c):
    try:
        try: a()
        except KeyError: return 1
        b()
        return 2
    finally: c()
)PY");
        check(python, pycdc, "finally after two inner tries", R"PY(def f(a,b,c):
    try:
        try: a()
        except KeyError: return 1
        try: b()
        except ValueError: return 2
        return 3
    finally: c()
)PY");
        check(python, pycdc, "finally after ordinary handler", R"PY(def f(a,b,c):
    try:
        try: a()
        except KeyError: b()
        b(1)
    finally: c()
)PY");
        check(python, pycdc, "finally after a complete try-else", R"PY(def f(read, update, done):
    try:
        update()
        try:
            value = read()
        except ValueError:
            value = 0
        else:
            value = update(value)
    finally:
        done()
    return value
)PY");
        check(python, pycdc, "with inside a handler before a bare raise", R"PY(def f(start, lock, clean, done):
    try:
        start()
    except ValueError:
        with lock:
            clean()
        raise
    done()
)PY");
        check(python, pycdc, "cell variables in an optimized-away closure", R"PY(def f(value, show):
    if 0:
        x = y = None
        lambda: (x, y, value)
    show(value)
)PY");
        check(python, pycdc, "unreachable statements inside an else suite", R"PY(def f(flag, work):
    if flag:
        work(1)
    else:
        work(2)
        return
        work(3)
    work(4)
)PY");
        check(python, pycdc, "decision tree repeated default", R"PY(def f(a,b,c,d,e,g):
    if a():
        if b():
            if c():
                if not d():
                    if e(): return g()
            else:
                if e(): return g()
        elif c():
            if d():
                if e(): return g()
            else:
                if e(): return g()
        else:
            if e(): return g()
    else:
        if e(): return g()
)PY");
        check(python, pycdc, "nested cond loop two else", R"PY(def f(a,b,c,d,g):
    while a():
        if b():
            if c(): return g()
            else: d()
        elif d():
            if c(): return 1
        else: g()
    return 2
)PY");
        check(python, pycdc, "conditional subscript at start of else", R"PY(def f(a, b, xs):
    if a:
        result = xs[2]
    else:
        result = xs[0][0] if b else xs[1]
    return result
)PY");
        check(python, pycdc, "conditional arithmetic at start of else", R"PY(def f(a, b, x):
    if a:
        result = x
    else:
        result = x - 1 if b else x
        result *= 2
    return result
)PY");
        check(python, pycdc, "for body tail alternatives", R"PY(def f(xs, a, b, c):
    for x in xs:
        if a(x):
            b(x)
        else:
            c(x)
    return 1
)PY");
        check(python, pycdc, "explicit continue before following work", R"PY(def f(xs, a, b, c):
    for x in xs:
        if a(x):
            b(x)
            continue
        c(x)
    return 1
)PY");
        check(python, pycdc, "consecutive nested tests share a false edge", R"PY(def f(a, b, c, work):
    if not a:
        if b and c:
            work()
)PY");
        check(python, pycdc, "nested return has its own closing jump", R"PY(def f(a, b):
    if a:
        if not b:
            return 1
    return 2
)PY");
        check(python, pycdc, "shared false edge inside a conjunction", R"PY(def f(a, b, c, d):
    if not a and b:
        if c and d:
            return 1
    return 2
)PY");
        check(python, pycdc, "for body disjunction with a threaded false edge", R"PY(def f(xs, a, b, work):
    for x in xs:
        if a(x) or b(x):
            work(x)
    return 1
)PY");
        check(python, pycdc, "terminal statement alternatives survive their join", R"PY(class C(object):
    def f(self, a, b):
        if a:
            self.value += b
        else:
            self.value = 1
)PY");
        check(python, pycdc, "explicit final return after another return", R"PY(def f(a):
    if a:
        return 1
    return 2
    return
)PY");
        check(python, pycdc, "nested guard at a for body alternative", R"PY(def f(xs, a, b, c, d):
    for x in xs:
        if a(x):
            if b(x):
                c(x)
        else:
            d(x)
    return 1
)PY");
        check(python, pycdc, "augmented attribute store in nested loop guard", R"PY(def f(xs, a, b, work):
    for x in xs:
        if a(x):
            work(x)
            if b(x):
                x.value -= 1
        else:
            x.value += 1
    return 1
)PY");
        check(python, pycdc, "nested test before following statement in loop else arm", R"PY(def f(xs, a, b, work):
    for x in xs:
        if a(x):
            work(1)
        else:
            if b(x):
                work(2)
            work(3)
    return 1
)PY");
        const auto alternate_loop = python.compile(bytes(R"PY(def f(xs, a, b, work):
    for x in xs:
        if a(x):
            work(1)
        else:
            if b(x):
                work(2)
    work(3)
)PY"), "loop-alternate-layouts");
        Bytes loop_bytecode{3, 0xf3, 13, 10, 0, 0, 0, 0};
        loop_bytecode.insert(loop_bytecode.end(), alternate_loop.begin(), alternate_loop.end());
        nxscriptpp::PycdcAlternatives loop_alternatives;
        const auto structured = pycdc.decompile(loop_bytecode, nxscriptpp::PycdcLayout::structured, &loop_alternatives);
        const auto folded = pycdc.decompile(loop_bytecode, nxscriptpp::PycdcLayout::folded);
        if (!loop_alternatives.folded || structured == folded || !python.verify(alternate_loop, bytes(structured)) ||
            !python.verify(alternate_loop, bytes(folded))) {
            throw std::runtime_error("loop-tail alternate layouts lost a branch or the code after the loop");
        }
        check(python, pycdc, "bare return with unreachable code", R"PY(def f(work):
    return
    work()
)PY");
        check(python, pycdc, "chained assignment of None", R"PY(class _Example(object):
    def f(self):
        self.a = self.b = self.c = None
        local1 = local2 = None
        return local1, local2
)PY");
        check(python, pycdc, "nested statement and continuation inside else", R"PY(def f(a, b, work):
    if a:
        work(1)
    else:
        if b:
            work(2)
        else:
            work(3)
        work(4)
    work(5)
)PY");
        check(python, pycdc, "short circuit straight to the statement body", R"PY(def f(a, b, c, d, work):
    if a() or b() and (c() or d()):
        work(1)
    else:
        work(2)
)PY");
        check(python, pycdc, "private declaration in an underscored class", R"PY(class _Example(object):
    def __private(self):
        return 1
    def call(self):
        return self.__private()
)PY");
        check(python, pycdc, "chained slice targets", R"PY(def f(a, b, c, d, lo, hi, value):
    a[:] = b[lo:] = c[:hi] = d[lo:hi] = value()
    a.x = b[:] = (c, d) = value()
)PY");
        check(python, pycdc, "exec expression and namespaces", R"PY(def f(a, b, c, ns):
    exec (a in b)
    exec ((a in b) and c) in ns
    exec (not a in b) in ns, ns
)PY");
        check(python, pycdc, "redirected print with logical and comparison operands", R"PY(def f(a, b, c, d, stream):
    print >> (a() or b()), (c() or d()), a()
    print >> stream, a() < b() < c(), (a() and c()), d()
)PY");
        check(python, pycdc, "short-circuited yield discarded at a join", R"PY(def f(a, b, c, d):
    a() and (yield b())
    c() or (yield d())
)PY");
        check(python, pycdc, "mixed conditions with a shared success edge", R"PY(def f(a, b, c, d, work):
    if (a() and b()) or (c() or d()):
        work(1)
    else:
        work(2)
    while (a() and b()) or (c() or d()):
        if work(3):
            break
        if work(4):
            continue
    else:
        work(5)
)PY");
        check(python, pycdc, "conditional values in loop headers", R"PY(def f(a, b, c, work):
    for x in a if b else c:
        work(x)
    while a if b else c:
        if work(1):
            break
)PY");
        check(python, pycdc, "comprehensions inside statement loop headers", R"PY(def f(a, b, c, work):
    for x in [y for y in b if c]:
        work(x)
    while [y for y in b if c]:
        if work(1):
            break
        work([x for x in a])
)PY");
        check(python, pycdc, "return of a conditional short-circuit operand", R"PY(def f(a, b, c, d):
    return a and (b if c else d)
def g(a, b, c, d):
    return a or (b if c else d)
)PY");
        check(python, pycdc, "container and expanded-call operands in loop headers", R"PY(def f(a, b, c, d, lo, hi, value, work):
    for x in [a()] if b else c:
        work(x)
    for x in a(*b, **c) if d else value:
        work(x)
    for x in {lo: value()} if d else c:
        work(x)
    while a[lo:hi] if b else c:
        if work(1):
            break
)PY");
        check(python, pycdc, "threaded test of a conditional false arm", R"PY(def f(a, b, c, d, work):
    if a if b else c and d:
        work(1)
    else:
        work(2)
    return [v for v in range(3) if (a if b else c and d)]
)PY");
        check(python, pycdc, "constant-true loop and continuation", R"PY(def f(g, work):
    while 1:
        if g():
            break
        work()
    return work(1)
)PY");
        check(python, pycdc, "constant-true loops in alternate suites", R"PY(def f(g, h, work):
    if g():
        while 1:
            work(1)
    else:
        while 1:
            if h():
                break
            work(2)
    return work(3)
)PY");
        check(python, pycdc, "compound loop test with backward rejection edges", R"PY(def f(xs, a, b, c, work):
    for x in xs:
        if a(x) and (not b(x) or c(x)):
            work(x)
    return work(1)
)PY");
        check(python, pycdc, "inner else at a threaded loop-tail separator", R"PY(def f(xs, test, emit):
    for x in xs:
        if test(x):
            if test(1):
                emit(x, 1)
            else:
                emit(x, 2)
        else:
            if test(2):
                emit(x, 3)
            else:
                emit(x, 4)
    return emit(0)
)PY");
        check(python, pycdc, "threaded loop guard before explicit continue", R"PY(def f(xs, test, emit):
    for x in xs:
        if test(x):
            if test(1) and test(2):
                emit(x, 1)
            continue
        if test(3):
            emit(x, 2)
    return emit(0)
)PY");
        check(python, pycdc, "comparison chain inside a tested predicate", R"PY(def f(x, a, b):
    if a() or b() and -1 <= x <= 1:
        return 1
    return 0
)PY");
        check(python, pycdc, "continue in an if else suite", R"PY(def f(xs, test, emit):
    for x in xs:
        if test(x):
            emit(x, 1)
        else:
            emit(x, 2)
            continue
        emit(x, 3)
    return emit(0)
)PY");
        check(python, pycdc, "for else continues the enclosing loop", R"PY(def f(xs, inner, test, emit):
    for x in xs:
        for y in inner(x):
            if test(y):
                break
        else:
            continue
        emit(y)
    return emit(0)
)PY");
        check(python, pycdc, "try else after a handler skips the loop tail", R"PY(def f(xs, read, test, work):
    for x in xs:
        try:
            result = read(x)
        except ValueError as err:
            if test(err):
                work(x)
                continue
        else:
            return work(result)
    return work()
)PY");
        check(python, pycdc, "empty success suite with a common threaded exit", R"PY(def f(a, b, c, gate, work):
    if gate():
        if a() and (b() or c()):
            pass
        else:
            work(1)
    return work(2)
)PY");
        const std::string gap(260, '\n');
        const auto optimizer_code = python.compile(bytes("x = 0\n" + gap + "y = None\n"
            "def f():\n" + gap + "    return 1 << 8\n"), "optimizer-gaps");
        Bytes gap_bytecode{3, 0xf3, 13, 10, 0, 0, 0, 0};
        gap_bytecode.insert(gap_bytecode.end(), optimizer_code.begin(), optimizer_code.end());
        nxscriptpp::PycdcAlternatives optimizer_alternatives;
        const auto optimized = pycdc.decompile(gap_bytecode, nxscriptpp::PycdcLayout::structured,
                                               &optimizer_alternatives);
        const auto kept_gaps = pycdc.decompile(gap_bytecode, nxscriptpp::PycdcLayout::optimizer_gaps);
        if (!optimizer_alternatives.optimizer_gaps || python.verify(optimizer_code, bytes(optimized)) ||
            !python.verify(optimizer_code, bytes(kept_gaps)))
            throw std::runtime_error("optimizer gap did not preserve the input's operand and name resolution");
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
