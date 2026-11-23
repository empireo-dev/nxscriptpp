#pragma once

#include "job.h"

#include <memory>

namespace nxscriptpp {

class Pycdc;
class Rotor;

class Worker {
public:
    Worker();
    ~Worker();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void process(const WorkerJob& job);

    bool get_python_loaded() const noexcept;
    bool get_pycdc_loaded() const noexcept;
    bool get_rotor_loaded() const noexcept;

private:
    void init_python();
    void init_pycdc();
    void init_rotor();

    // Set only after successful initialization. Reusable resources will be
    // owned here when their tools are added; job data belongs to the caller.
    bool _python_loaded = false;
    bool _pycdc_loaded = false;
    std::unique_ptr<Pycdc> _pycdc;
    bool _rotor_loaded = false;
    std::unique_ptr<Rotor> _rotor;
};

} // namespace nxscriptpp
