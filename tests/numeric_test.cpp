#include "worker/tools/pycdc.h"
#include "worker/tools/verify.h"
// Parse pycdc's CodeFlags before Python.h introduces similarly named macros.
#include <bytecode.h>
#include <pyc_object.h>
#include <pyc_module.h>
#include <data.h>
#include <Python.h>
#include <marshal.h>
#include <code.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <locale>
#include <memory>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Release { void operator()(PyObject* object) const { Py_XDECREF(object); } };
using Object = std::unique_ptr<PyObject, Release>;
Object checked(PyObject* object) {
    if (!object) { PyErr_Print(); throw std::runtime_error("Python fixture/compiler failed"); }
    return Object(object);
}
void require(bool condition, const std::string& message) { if (!condition) throw std::runtime_error(message); }
std::size_t tested = 0, nan_rejected = 0;
std::map<int, std::size_t> types;
bool same(PyObject* expected, PyObject* actual) {
    if (Py_TYPE(expected) != Py_TYPE(actual)) return false;
    if (PyFloat_Check(expected)) {
        const double a=PyFloat_AS_DOUBLE(expected), b=PyFloat_AS_DOUBLE(actual);
        return std::memcmp(&a,&b,sizeof(double))==0;
    }
    if (PyComplex_Check(expected)) {
        const auto a=PyComplex_AsCComplex(expected), b=PyComplex_AsCComplex(actual);
        return std::memcmp(&a.real,&b.real,sizeof(double))==0 && std::memcmp(&a.imag,&b.imag,sizeof(double))==0;
    }
    return PyObject_RichCompareBool(expected,actual,Py_EQ)==1;
}
Object fixture(PyObject* value, const std::string& code = std::string("\x64\0\0\x5a\0\0\x64\1\0\x53",10), PyObject* constants = nullptr) {
    auto base=checked(Py_CompileString("value=0\n","numeric.py",Py_file_input));
    auto* c=reinterpret_cast<PyCodeObject*>(base.get());
    auto bytes=checked(PyString_FromStringAndSize(code.data(),code.size()));
    auto pool=checked(constants ? (Py_INCREF(constants),constants) : PyTuple_Pack(2,value,Py_None));
    return checked(reinterpret_cast<PyObject*>(PyCode_New(0,0,8,c->co_flags,bytes.get(),pool.get(),
        c->co_names,c->co_varnames,c->co_freevars,c->co_cellvars,c->co_filename,c->co_name,1,c->co_lnotab)));
}
std::string render(PyObject* value, int version) {
    auto original=fixture(value);
    auto bytes=checked(PyMarshal_WriteObjectToString(original.get(),version));
    std::vector<std::uint8_t> pyc{3,0xf3,13,10,0,0,0,0};
    const auto* start=reinterpret_cast<const std::uint8_t*>(PyString_AS_STRING(bytes.get()));
    pyc.insert(pyc.end(),start,start+PyString_GET_SIZE(bytes.get()));
    PycBuffer input(pyc.data(),static_cast<int>(pyc.size()));
    PycModule module;module.loadFromData(input);
    require(input.atEof(), "numeric reader left trailing bytes");
    std::ostringstream source;
    const auto object=module.code()->getConst(0);
    ++types[object->type()];
    print_const(source,object,&module);
    return source.str();
}
Object evaluate(PyObject* code, bool shadow) {
    auto globals=checked(PyDict_New());
    require(PyDict_SetItemString(globals.get(),"__builtins__",PyEval_GetBuiltins())==0,"setting builtins");
    if (shadow) {
        auto poison=checked(PyInt_FromLong(123));
        PyDict_SetItemString(globals.get(),"float",poison.get());
        PyDict_SetItemString(globals.get(),"complex",poison.get());
    }
    auto executed=checked(PyEval_EvalCode(reinterpret_cast<PyCodeObject*>(code),globals.get(),globals.get()));
    auto* value=PyDict_GetItemString(globals.get(),"value");
    require(value!=nullptr,"generated source did not assign value");
    Py_INCREF(value);return Object(value);
}
void check(PyObject* value, int version=2) {
    const auto expression=render(value,version);
    const auto source="value="+expression+"\n";
    auto compiled=checked(Py_CompileString(source.c_str(),"numeric.py",Py_file_input));
    auto actual=evaluate(compiled.get(),true);
    require(same(value,actual.get()),"numeric value/type/sign changed: "+expression);
    // Booleans are names in Python 2.7 source, not literals. Retain upstream
    // spelling, but do not claim LOAD_CONST bool is an instruction-level match.
    if (!PyBool_Check(value)) {
        const auto original=fixture(value);
        const auto result=nxscriptpp::verify_code_objects(original.get(),compiled.get());
        const bool negative_zero_complex = PyComplex_Check(value) &&
            PyComplex_AsCComplex(value).real == 0.0 && PyComplex_AsCComplex(value).imag == 0.0 &&
            std::signbit(PyComplex_AsCComplex(value).real) && std::signbit(PyComplex_AsCComplex(value).imag);
        // CPython 2.7.3 does not fold unary negation of complex zero. Its value
        // is preserved, but our unchanged verifier must remain conservative.
        require(negative_zero_complex ? !static_cast<bool>(result) : static_cast<bool>(result),
                "unexpected native recompilation result: "+expression);
    }
    if (PyBool_Check(value)) {
        const auto original=fixture(value);
        require(!nxscriptpp::verify_code_objects(original.get(),compiled.get()),
                "Python 2 boolean name lookup was accepted as a constant");
    }
    ++tested;
}
void check_float(double value) {
    auto object=checked(PyFloat_FromDouble(value));check(object.get(),2);check(object.get(),0);
}
void check_complex(double re,double im) {
    auto object=checked(PyComplex_FromDoubles(re,im));check(object.get(),2);check(object.get(),0);
}
void reject_nan(double value) {
    auto floating=checked(PyFloat_FromDouble(value));
    auto real=checked(PyComplex_FromDoubles(value,1.0));
    auto imag=checked(PyComplex_FromDoubles(1.0,value));
    for(auto* object:{floating.get(),real.get(),imag.get()})for(int version:{0,2}) {
        bool threw=false;
        try { render(object,version); }
        catch(const std::runtime_error& e) { threw=std::string(e.what()).find("NaN constant")!=std::string::npos; }
        require(threw,"NaN was rendered as a name-dependent or lossy expression");++nan_rejected;
    }
}
struct Comma : std::numpunct<char> { char do_decimal_point() const override {return ',';} };
void integers() {
    check(Py_True);check(Py_False);
    for (long value:{0L,1L,-1L,std::numeric_limits<long>::min(),std::numeric_limits<long>::max(),-2147483647L-1,2147483647L}) {
        auto integer=checked(PyInt_FromLong(value));check(integer.get(),0);check(integer.get(),2);
    }
    for (const char* literal:{"0","1","-1","32767","32768","2147483648","-9223372036854775808","9223372036854775808",
         "123456789012345678901234567890123456789012345678901234567890"}) {
        auto integer=checked(PyLong_FromString(const_cast<char*>(literal),nullptr,10));check(integer.get(),0);check(integer.get(),2);
    }
    for(unsigned bits=1;bits<=4096;bits=bits<128 ? bits+1 : bits+127) {
        std::string literal="1"+std::string(bits,'0');
        auto integer=checked(PyLong_FromString(literal.data(),nullptr,2));check(integer.get());
        auto negative=checked(PyNumber_Negative(integer.get()));check(negative.get());
    }
}
void legacy_integers() {
    // Exercise I explicitly even on platforms whose Python int is only 32 bits.
    for (std::uint64_t bits : {0ULL,1ULL,0xffffffffffffffffULL,0x8000000000000000ULL,
                               0x7fffffffffffffffULL,0x100000000ULL,0xffffffff00000000ULL}) {
        std::vector<unsigned char> bytes{'I'};
        for(unsigned shift=0;shift<64;shift+=8) bytes.push_back(static_cast<unsigned char>(bits>>shift));
        auto expected=checked(PyMarshal_ReadObjectFromString(reinterpret_cast<char*>(bytes.data()),bytes.size()));
        PycBuffer input(bytes.data(),static_cast<int>(bytes.size()));PycModule module;
        auto object=LoadObject(&input,&module);++types[object->type()];
        std::ostringstream rendered;print_const(rendered,object,&module);
        const auto source="value="+rendered.str()+"\n";
        auto compiled=checked(Py_CompileString(source.c_str(),"numeric.py",Py_file_input));
        auto actual=evaluate(compiled.get(),true);
        require(same(expected.get(),actual.get()),"legacy int64 lost sign, width or Python type: "+rendered.str());
        auto original=fixture(expected.get());
        require(static_cast<bool>(nxscriptpp::verify_code_objects(original.get(),compiled.get())),"legacy int64 recompilation mismatch");
        ++tested;
    }
}
void malformed_numbers() {
    PycModule module;
    // INT_MIN must not be negated, and malformed textual numbers must fail.
    for (const std::vector<unsigned char>& bytes : {
        std::vector<unsigned char>{'l',0,0,0,128},
        std::vector<unsigned char>{'f',3,'1','.','x'},
        std::vector<unsigned char>{'f',0},
        std::vector<unsigned char>{'l',1,0,0,0,0,128}}) {
        bool rejected=false;
        try {
            PycBuffer input(bytes.data(),static_cast<int>(bytes.size()));
            const auto number=LoadObject(&input,&module);
            std::ostringstream rendered;print_const(rendered,number,&module);
        } catch (const std::runtime_error&) {rejected=true;}
        require(rejected,"malformed numeric constant accepted");
    }
}
void precedence() {
    nxscriptpp::Pycdc pycdc;
    for(const char* literal:{"-3","-3L","-3.25","-3.25j"}) {
        auto value=checked(PyRun_String(literal,Py_eval_input,PyModule_GetDict(PyImport_AddModule("__main__")),PyModule_GetDict(PyImport_AddModule("__main__"))));
        auto exponent=checked(PyInt_FromLong(2));
        auto constants=checked(PyTuple_Pack(3,value.get(),exponent.get(),Py_None));
        const std::string instructions("\x64\0\0\x64\1\0\x13\x5a\0\0\x64\2\0\x53",14);
        auto original=fixture(value.get(),instructions,constants.get());
        auto payload=checked(PyMarshal_WriteObjectToString(original.get(),2));
        std::vector<std::uint8_t> pyc{3,0xf3,13,10,0,0,0,0};
        auto* start=reinterpret_cast<std::uint8_t*>(PyString_AS_STRING(payload.get()));
        pyc.insert(pyc.end(),start,start+PyString_GET_SIZE(payload.get()));
        const auto source=pycdc.decompile(pyc);
        auto compiled=checked(Py_CompileString(source.c_str(),"numeric.py",Py_file_input));
        auto expected=evaluate(original.get(),false),actual=evaluate(compiled.get(),false);
        require(same(expected.get(),actual.get()),"numeric precedence changed: "+source);
    }
}
} // namespace
int main() {
    Py_FrozenFlag=1;Py_IgnoreEnvironmentFlag=1;Py_NoSiteFlag=1;Py_InitializeEx(0);
    int result=0;
    try {
        std::locale::global(std::locale(std::locale::classic(),new Comma));
        integers();
        legacy_integers();
        for(double value:{0.0,-0.0,1.0,-1.0,45.0,0.1,1.0000000000000002,
            std::numeric_limits<double>::max(),std::numeric_limits<double>::lowest(),
            std::numeric_limits<double>::min(),std::numeric_limits<double>::denorm_min(),
            std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()})check_float(value);
        const double inf=std::numeric_limits<double>::infinity();
        for(double re:{0.0,-0.0,1.0,-1.0,0.1,inf,-inf})
            for(double im:{0.0,-0.0,1.0,-1.0,0.1,inf,-inf})check_complex(re,im);
        std::uint64_t state=0x64dc2a3b01849271ULL;
        auto next=[&] {state^=state<<13;state^=state>>7;state^=state<<17;return state;};
        for(unsigned i=0;i<5000;++i) {
            double value=std::bit_cast<double>(next());
            if(std::isfinite(value))check_float(value);
        }
        for(unsigned i=0;i<1000;++i) {
            double re=std::bit_cast<double>(next()),im=std::bit_cast<double>(next());
            if(std::isfinite(re)&&std::isfinite(im))check_complex(re,im);
        }
        for(std::uint64_t bits:{0x7ff8000000000000ULL,0xfff8000000000000ULL,0x7ff8000000000123ULL,0x7ff0000000000001ULL})
            reject_nan(std::bit_cast<double>(bits));
        precedence();
        malformed_numbers();
        // Check nested numeric constants through the normal recursive renderer.
        auto real=checked(PyFloat_FromDouble(45.0));
        auto imaginary=checked(PyComplex_FromDoubles(0.0,2.5));
        auto tuple=checked(PyTuple_Pack(2,real.get(),imaginary.get()));
        check(tuple.get(),0);check(tuple.get(),2);
        for(int tag:{'i','I','l','f','g','x','y','T','F'})
            require(types[tag]>0,"numeric marshal type was not exercised");
        std::cout<<"Checked "<<tested<<" numeric literal round trips; "<<nan_rejected<<" NaN forms rejected; precedence preserved\n";
        for(const auto& [tag,count]:types) std::cout<<char(tag)<<": "<<count<<" ";
        std::cout<<"\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';result=1;}
    std::locale::global(std::locale::classic());Py_Finalize();return result;
}
