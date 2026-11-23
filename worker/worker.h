#pragma once

#include "ipc/job_wire.h"
#include "ipc/result_wire.h"

#include <iosfwd>
#include <memory>

namespace nxscriptpp {

class Pycdc;

class Worker {
public:
    Worker(std::istream& input, std::ostream& output);
    ~Worker();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void init_ipc();
    int run();

    bool get_python_loaded() const noexcept;
    bool get_pycdc_loaded() const noexcept;
    bool get_rotor_loaded() const noexcept;

private:
    ipc::ResultWire process(const ipc::JobWire& job);
    void init_python();
    void init_pycdc();
    void init_rotor();

    std::istream& _input;
    std::ostream& _output;

    // Set only after successful initialization. Reusable resources will be
    // owned here when their tools are added; job data stays local to run().
    bool _python_loaded = false;
    bool _pycdc_loaded = false;
    std::unique_ptr<Pycdc> _pycdc;
    bool _rotor_loaded = false;
};

} // namespace nxscriptpp
