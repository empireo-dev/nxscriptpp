#include "worker/tools/python_tools.h"

#include <Python.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

std::vector<std::uint8_t> read_file(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    if (size < 0 || size > 128 * 1024 * 1024)
        throw std::runtime_error("cannot open input or input exceeds 128 MiB");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("cannot read input");
    return bytes;
}

int verify(const std::filesystem::path& original_path, const std::filesystem::path& candidate_path)
{
    constexpr std::array<std::uint8_t, 4> magic{0x03, 0xf3, 0x0d, 0x0a};
    constexpr std::size_t header_size = 8;
    const auto original = read_file(original_path);
    if (original.size() <= header_size || !std::equal(magic.begin(), magic.end(), original.begin()))
        throw std::runtime_error("expected a stock Python 2.7 .pyc file");
    const auto candidate = read_file(candidate_path);

    nxscriptpp::PythonTools python;
    nxscriptpp::VerificationMiss miss;
    const auto result = python.verify(std::span(original).subspan(header_size), candidate, &miss);
    constexpr std::array statuses{"same", "different", "inconclusive"};
    constexpr std::array stages{"exact", "normalized", "control_flow"};
    std::cout << statuses.at(static_cast<std::size_t>(result.status)) << ' '
              << stages.at(static_cast<std::size_t>(result.stage)) << '\n'
              << result.reason << '\n';
    if (!miss.scope.empty())
        std::cout << "Scope " << miss.scope << ", original line " << miss.first_line
                  << ", depth " << miss.depth << '\n';
    return result ? 0 : 1;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    if (argc != 3) {
        std::cerr << "Usage: verify_candidate original.pyc candidate.py\n";
        return 2;
    }

    Py_FrozenFlag = 1;
    Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1;
    Py_DontWriteBytecodeFlag = 1;
    Py_InitializeEx(0);
    int status = 2;
    try {
        status = verify(argv[1], argv[2]);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    Py_Finalize();
    return status;
}
