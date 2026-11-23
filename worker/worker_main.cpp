#include "worker_main.h"
#include "worker.h"

#include <iostream>

namespace nxscriptpp {

int worker_main()
{
    Worker worker(std::cin, std::cout);
    worker.init_ipc();
    return worker.run();
}

} // namespace nxscriptpp
