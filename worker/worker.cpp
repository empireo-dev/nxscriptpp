#include "worker.h"
#include "tools/pycdc.h"
#include "tools/rotor.h"

#include <Python.h>

static_assert(PY_MAJOR_VERSION == 2 && PY_MINOR_VERSION == 7 && PY_MICRO_VERSION == 3);

#include <stdexcept>
#include <string>

namespace nxscriptpp {

Worker::Worker() = default;

Worker::~Worker()
{
    if (_python_loaded)
        Py_Finalize();
}

void Worker::process(const WorkerJob& /*job*/)
{
    // TODO: Select the requested pipeline and lazily initialize only its tools.
    throw std::logic_error("draft: worker processing is not implemented");
}

void Worker::init_python()
{
    if (_python_loaded)
        return;
    Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1;
    Py_DontWriteBytecodeFlag = 1;
    // Keep signal handling with the worker process rather than the interpreter.
    Py_InitializeEx(0);

    _python_loaded = true;
}

void Worker::init_pycdc()
{
    if (_pycdc_loaded)
        return;
    _pycdc = std::make_unique<Pycdc>();
    _pycdc_loaded = true;
}

void Worker::init_rotor()
{
    if (_rotor_loaded)
        return;
    // HPMA's cipher parameter, assembled as in the original nxscript tool.
    const std::string dn = "j2h56ogodh3se";
    const std::string dt = "=dziaq.";
    const std::string df = "|os=5v7!\"-234";
    std::string key;
    key.reserve(297);
    for (int index = 0; index < 4; ++index)
        key += dn;
    for (int index = 0; index < 5; ++index)
        key += dt + dn + df;
    key += "!#";
    for (int index = 0; index < 7; ++index)
        key += dt;
    for (int index = 0; index < 2; ++index)
        key += df;
    key += "*&'";
    _rotor = std::make_unique<Rotor>(key);
    _rotor_loaded = true;
}

bool Worker::get_python_loaded() const noexcept
{
    return _python_loaded;
}

bool Worker::get_pycdc_loaded() const noexcept
{
    return _pycdc_loaded;
}

bool Worker::get_rotor_loaded() const noexcept
{
    return _rotor_loaded;
}

} // namespace nxscriptpp
