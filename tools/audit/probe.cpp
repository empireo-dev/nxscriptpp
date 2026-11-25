#include "master.h"
#include "worker/worker.h"
#include "worker/worker_main.h"
#include "worker/tools/opcode.h"

#include <fstream>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <string>

unsigned long long audit_job_id = 0;

void audit_error(const char* kind, const char* message)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    for (const unsigned char c : std::string(message)) {
        hex += digits[c >> 4];
        hex += digits[c & 15];
    }
    std::fprintf(stderr, "AUDIT %s %llu %s\n", kind, audit_job_id, hex.c_str());
}

// Optional audit-only capture, used on filtered failure sets for diagnosis.
void audit_candidate(const void* data, std::size_t size) noexcept
{
    try {
        const auto* root = std::getenv("NXSCRIPTPP_AUDIT_CANDIDATES");
        if (!root) return;
        const auto path = std::filesystem::path(root) / (std::to_string(audit_job_id) + ".pycdc.py");
        std::ofstream output(path, std::ios::binary);
        output.write(static_cast<const char*>(data), size);
        if (!output) audit_error("SAVE_ERROR", "cannot save pycdc candidate");
    } catch (const std::exception& error) {
        audit_error("SAVE_ERROR", error.what());
    }
}

[[noreturn]] void audit_memory_failure() noexcept
{
    // No allocation here: the worker may already be at its address-space limit.
    std::fprintf(stderr, "AUDIT MEMORY_ERROR %llu 6d656d6f72795f6c696d6974\n", audit_job_id);
    std::_Exit(88);
}

std::string hex(const std::string& value)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (const unsigned char c : value) {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}

int main(int argc, char** argv)
{
    try {
        if (argc == 2 && std::string(argv[1]) == nxscriptpp::worker_mode_argument)
            return nxscriptpp::worker_main();
        if (argc == 4 && std::string(argv[1]) == "prepare") {
            nxscriptpp::Worker worker;
            std::ifstream list(argv[2]);
            if (!list) throw std::runtime_error("cannot read input list");
            std::string path;
            std::filesystem::create_directories(argv[3]);
            while (std::getline(list, path)) {
                const auto name = std::filesystem::path(path).filename().string();
                try {
                    std::ifstream input(path, std::ios::binary);
                    if (!input) throw std::runtime_error("cannot open encrypted input");
                    nxscriptpp::Buffer enc{std::istreambuf_iterator<char>(input), {}};
                    auto decrypted = worker.decrypt(std::move(enc));
                    if (decrypted.error) throw std::runtime_error(*decrypted.error);
                    auto payload = nxscriptpp::deobfuscate(std::span(decrypted.data).subspan(8));
                    auto output = std::filesystem::path(argv[3]) / name;
                    output.replace_extension(".pyc");
                    std::ofstream file(output, std::ios::binary);
                    const unsigned char header[] = {3, 0xf3, 13, 10, 0, 0, 0, 0};
                    file.write(reinterpret_cast<const char*>(header), 8);
                    file.write(reinterpret_cast<const char*>(payload.data()), payload.size());
                    if (!file) throw std::runtime_error("preparation write failed");
                    std::cout << "PREP\t" << name << '\t' << decrypted.path.generic_string() << std::endl;
                } catch (const std::exception& error) {
                    auto output = std::filesystem::path(argv[3]) / name;
                    output.replace_extension(".pyc");
                    std::filesystem::remove(output);
                    std::cout << "PREP_ERROR\t" << name << '\t' << hex(error.what()) << std::endl;
                }
            }
            return 0;
        }
        if (argc != 4) throw std::runtime_error("expected input, output and worker count");
        nxscriptpp::Options options;
        options.operation = nxscriptpp::Operation::decompile;
        options.input = argv[1];
        options.output = argv[2];
        const auto count = std::stoul(argv[3]);
        nxscriptpp::Master master(options, count);
        for (const auto& job : master.get_jobs())
            std::cout << "JOB\t" << job.id << '\t' << job.path.filename().string() << std::endl;
        if (!master.get_jobs().empty()) {
            master.init_workers(count);
            master.run();
        }
        for (const auto& result : master.get_results())
            std::cout << "FINAL\t" << result.id << '\t' << bool(result.failure) << '\t'
                      << (result.failure ? hex(result.failure->message) : "") << std::endl;
        for (const auto& job : master.get_jobs())
            if (job.force_uncompyle6) std::cout << "RETRY\t" << job.id << std::endl;
    } catch (const std::exception& error) {
        std::cerr << "AUDIT FATAL " << error.what() << std::endl;
        return 1;
    }
}
