#include "worker.h"
#include "tools/pycdc.h"
#include "tools/python_tools.h"
#include "tools/rotor.h"
#include "tools/marshal.h"
#include "tools/opcode.h"
#include "keys.h"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <bit>
#include <iomanip>
#include <sstream>
#include <span>
#include <limits>

#include <Python.h>

static_assert(PY_MAJOR_VERSION == 2 && PY_MINOR_VERSION == 7 && PY_MICRO_VERSION == 3);

#include <stdexcept>
#include <string>

namespace nxscriptpp {

namespace {
namespace fs = std::filesystem;
constexpr std::size_t max_payload = 64 * 1024 * 1024;
constexpr std::array<std::uint8_t, 8> pyc_header{3, 0xf3, 13, 10, 0, 0, 0, 0};

std::string text(const fs::path& path)
{
    const auto utf8 = path.generic_u8string();
    return {utf8.begin(), utf8.end()};
}

fs::path safe_path(std::string path, bool allow_empty = false)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty() && allow_empty)
        return {};
    if (path.empty())
        throw std::runtime_error("empty script path");
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ')
            throw std::runtime_error("invalid relative script path: " + path);
        for (const unsigned char ch : part)
            if (ch < 32 || std::string_view("<>:\"|?*").find(ch) != std::string_view::npos)
                throw std::runtime_error("invalid relative script path: " + path);
        auto base = part.substr(0, part.find('.'));
        for (auto& ch : base)
            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" ||
            (base.size() == 4 && (base.starts_with("COM") || base.starts_with("LPT")) &&
             base[3] >= '1' && base[3] <= '9'))
            throw std::runtime_error("reserved script path: " + path);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return fs::path(std::u8string(path.begin(), path.end()));
}

std::span<const std::uint8_t> marshal_payload(const Buffer& data)
{
    std::span<const std::uint8_t> result(data);
    if (result.size() >= 8 && std::equal(pyc_header.begin(), pyc_header.begin() + 4, result.begin()))
        result = result.subspan(8);
    if (result.empty() || result.front() != 'c')
        throw std::runtime_error("expected Python 2.7 bytecode");
    return result;
}

Buffer repair_decompilation_input(const Buffer& bytecode)
{
    using namespace std::string_view_literals;
    constexpr std::string_view function = "read_audio_base64";
    const auto payload = marshal_payload(bytecode);
    const std::string_view raw(reinterpret_cast<const char*>(payload.data()), payload.size());
    if (raw.find(function) == std::string_view::npos) return {};

    // UgcManager's ternary jumps into the path load instead of over it.
    // Match the original instructions and fingerprint the serialized code
    // header, constants, names and variable tables independently of filename.
    constexpr std::string_view instructions =
        "\x74\x00\x00\x74\x01\x00\x7c\x00\x00\x74\x02\x00\x6a\x03\x00\x83"
        "\x02\x00\x72\x27\x00\x74\x02\x00\x6a\x04\x00\x7c\x00\x00\x64\x01"
        "\x00\x83\x02\x00\x6e\x00\x00\x7c\x00\x00\x64\x02\x00\x83\x02\x00"
        "\x8f\x28\x00\x7d\x01\x00\x74\x02\x00\x6a\x05\x00\x74\x06\x00\x6a"
        "\x07\x00\x7c\x01\x00\x6a\x08\x00\x83\x00\x00\x83\x01\x00\x64\x01"
        "\x00\x83\x02\x00\x7d\x02\x00\x57\x64\x00\x00\x51\x58\x7c\x02\x00"
        "\x53"sv;
    constexpr std::size_t code_header_size = 17;
    constexpr std::size_t fingerprint_size = 303;
    constexpr std::size_t jump_operand = 37;
    const marshal::MarshalCode module(payload);
    for (const auto& code : module.get_codes()) {
        const auto& field = code.instructions;
        if (!std::ranges::equal(code.name.value, function) || field.kind != 's' ||
            raw.substr(field.end - field.value.size(), field.value.size()) != instructions ||
            field.start < code_header_size)
            continue;
        const auto start = field.start - code_header_size;
        if (code.filename.start - start != fingerprint_size ||
            crc32(0, payload.data() + start, fingerprint_size) != 0x6751f2e5u)
            continue;

        Buffer repaired = bytecode;
        const auto instruction_start = pyc_header.size() + field.end - instructions.size();
        repaired[instruction_start + jump_operand] = 3; // Skip the false arm's LOAD_FAST.
        return repaired;
    }
    return {};
}

void note_decompilation_repair(Buffer& source)
{
    constexpr std::string_view note =
        "\n# nxscriptpp repaired a malformed branch in read_audio_base64 before verification.\n";
    source.insert(source.end(), note.begin(), note.end());
}

Buffer filenames(const marshal::MarshalCode& module, const std::string& name)
{
    std::vector<marshal::StringChange> changes;
    changes.reserve(module.get_codes().size());
    for (const auto& code : module.get_codes())
        changes.push_back({code.filename, Buffer(name.begin(), name.end())});
    return module.replace_strings(std::move(changes));
}

} // namespace

std::uint32_t script_archive_id(fs::path path)
{
    auto name = text(path);
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.starts_with("lib/")) name.erase(0, 4);
    path = fs::path(std::u8string(name.begin(), name.end()));
    path.replace_extension(".nxs");
    name = text(path);
    std::replace(name.begin(), name.end(), '/', '\\');
    // MurmurHash3 x86_32, matching NeoX entry IDs.
    std::uint32_t hash = keys::archive_hash_seed;
    const auto mix = [](std::uint32_t value) {
        return std::rotl(value * 0xcc9e2d51u, 15) * 0x1b873593u;
    };
    std::size_t i = 0;
    for (; name.size() - i >= 4; i += 4) {
        std::uint32_t value = 0;
        for (unsigned j = 0; j < 4; ++j)
            value |= std::uint32_t{static_cast<unsigned char>(name[i + j])} << (8 * j);
        hash = std::rotl(hash ^ mix(value), 13) * 5u + 0xe6546b64u;
    }
    std::uint32_t tail = 0;
    for (unsigned j = 0; i + j < name.size(); ++j)
        tail |= std::uint32_t{static_cast<unsigned char>(name[i + j])} << (8 * j);
    if (i != name.size()) hash ^= mix(tail);
    hash ^= static_cast<std::uint32_t>(name.size());
    hash ^= hash >> 16; hash *= 0x85ebca6bu;
    hash ^= hash >> 13; hash *= 0xc2b2ae35u;
    hash ^= hash >> 16;
    return hash;
}

namespace {
std::string archive_name(const fs::path& path)
{
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << script_archive_id(path) << ".enc";
    return out.str();
}
} // namespace

WorkerResult Worker::decrypt(Buffer data, const fs::path& encrypted_folder)
{
    try {
        if (data.empty()) throw std::runtime_error("empty encrypted input");
        if (data.front() != 'c') {
            const bool marked = data.size() >= 2 &&
                std::ranges::any_of(keys::wrapped_markers, [&data](const auto& marker) {
                    return data[0] == marker[0] && data[1] == marker[1];
                });
            if (!marked)
                throw std::runtime_error("missing encrypted script marker (expected 1D 04 or 15 23)");
            // Rotor decryption; key-derived tables are initialized only once.
            init_rotor();
            _rotor->decrypt(data);
            // Inflate a zlib stream, enforcing the expanded-size limit.
            z_stream stream{};
            if (data.size() > std::numeric_limits<uInt>::max())
                throw std::runtime_error("encrypted input is too large");
            stream.next_in = data.data();
            stream.avail_in = static_cast<uInt>(data.size());
            if (inflateInit(&stream) != Z_OK) throw std::runtime_error("zlib initialization failed");
            struct End { z_stream* stream; ~End() { inflateEnd(stream); } } end{&stream};
            Buffer inflated;
            std::array<std::uint8_t, 32768> chunk;
            int status;
            do {
                stream.next_out = chunk.data();
                stream.avail_out = static_cast<uInt>(chunk.size());
                status = inflate(&stream, Z_NO_FLUSH);
                if (status != Z_OK && status != Z_STREAM_END)
                    throw std::runtime_error("invalid or incomplete encrypted zlib stream");
                const auto produced = chunk.size() - stream.avail_out;
                if (produced > max_payload - inflated.size())
                    throw std::runtime_error("decrypted payload exceeds 64 MiB");
                inflated.insert(inflated.end(), chunk.begin(), chunk.begin() + produced);
            } while (status != Z_STREAM_END);
            if (stream.avail_in) throw std::runtime_error("trailing data after encrypted zlib stream");
            data = std::move(inflated);
            // Remove the partial mask, then restore byte order.
            for (std::size_t i = 0; i < std::min(data.size(), keys::mask_length); ++i)
                data[i] ^= keys::xor_mask;
            std::reverse(data.begin(), data.end());
        }
        if (data.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        marshal::MarshalCode module(data);
        const auto original = module.get_codes().back().filename.value;
        auto script = safe_path(std::string(original.begin(), original.end()));
        script.replace_extension(".pyc");
        const auto folder = safe_path(text(encrypted_folder), true);
        // Remove the game's source filenames; retain only archive-folder metadata.
        const auto metadata = text(folder);
        auto payload = filenames(module, metadata);
        Buffer output(pyc_header.begin(), pyc_header.end());
        output.insert(output.end(), payload.begin(), payload.end());
        return {std::move(output), folder / script, {}};
    } catch (const std::exception& error) {
        return {{}, {}, error.what()}; // No intermediate artifact for this command.
    }
}

WorkerResult Worker::encrypt(Buffer data, const fs::path& relative_path,
                             const std::optional<fs::path>& script_path)
{
    try {
        const auto payload = marshal_payload(data);
        if (payload.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        marshal::MarshalCode module(payload);
        const auto baked = module.get_codes().back().filename.value;
        const std::string metadata(baked.begin(), baked.end());
        const auto folder = safe_path(metadata, true);
        auto script = safe_path(text(script_path ? *script_path : relative_path));
        if (!script_path && !folder.empty()) {
            const auto relative = script.lexically_relative(folder);
            // A tree input includes the folder prefix; a single-file input may not.
            if (!relative.empty() && relative != "." && *relative.begin() != "..") script = relative;
        }
        script.replace_extension(".py");
        auto filename = text(script);
        std::replace(filename.begin(), filename.end(), '/', '\\');
        // Bake the script's path relative to its archive root, in all code objects.
        auto output = filenames(module, filename);
        if (output.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        // Reverse and mask before zlib compression.
        std::reverse(output.begin(), output.end());
        for (std::size_t i = 0; i < std::min(output.size(), keys::mask_length); ++i)
            output[i] ^= keys::xor_mask;
        uLongf size = compressBound(static_cast<uLong>(output.size()));
        Buffer compressed(size);
        if (compress2(compressed.data(), &size, output.data(), static_cast<uLong>(output.size()),
                      Z_BEST_COMPRESSION) != Z_OK)
            throw std::runtime_error("zlib compression failed");
        compressed.resize(size);
        // Rotor encryption uses the same persistent, lazily constructed tool.
        init_rotor();
        _rotor->encrypt(compressed);
        return {std::move(compressed), folder / archive_name(script), {}};
    } catch (const std::exception& error) {
        return {{}, {}, error.what()};
    }
}

WorkerResult Worker::deobfuscate(Buffer data)
{
    try {
        const auto payload = marshal_payload(data);
        auto transformed = nxscriptpp::deobfuscate(payload);
        // Preserve an existing Python 2.7 header, or supply one for bare marshal.
        Buffer output;
        output.reserve(8 + transformed.size());
        if (payload.size() != data.size())
            output.insert(output.end(), data.begin(), data.begin() + 8);
        else
            output.insert(output.end(), pyc_header.begin(), pyc_header.end());
        output.insert(output.end(), transformed.begin(), transformed.end());
        return {std::move(output), {}, {}};
    } catch (const std::exception& error) {
        return {{}, {}, error.what()};
    }
}

WorkerResult Worker::obfuscate(Buffer data)
{
    try {
        const auto payload = marshal_payload(data);
        auto transformed = nxscriptpp::obfuscate(payload);
        // Preserve an existing Python 2.7 header, or supply one for bare marshal.
        Buffer output;
        output.reserve(8 + transformed.size());
        if (payload.size() != data.size())
            output.insert(output.end(), data.begin(), data.begin() + 8);
        else
            output.insert(output.end(), pyc_header.begin(), pyc_header.end());
        output.insert(output.end(), transformed.begin(), transformed.end());
        return {std::move(output), {}, {}};
    } catch (const std::exception& error) {
        return {{}, {}, error.what()};
    }
}

WorkerResult Worker::decompile(Buffer data, bool force_uncompyle6,
                               const DecompileProgress& progress)
{
    const auto payload = marshal_payload(data);
    init_python();
    Buffer bytecode;
    if (payload.size() == data.size()) {
        bytecode.assign(pyc_header.begin(), pyc_header.end());
        bytecode.insert(bytecode.end(), data.begin(), data.end());
    } else {
        bytecode = std::move(data);
    }
    const auto repaired = repair_decompilation_input(bytecode);
    const auto& decompilation_input = repaired.empty() ? bytecode : repaired;
    const auto original = marshal_payload(decompilation_input);
    bool fast_rejected = false;
    VerificationStage tier{};
    if (!force_uncompyle6) {
        // Notify before entering native code. IPC failures must escape this catch.
        if (progress) progress(DecompileStage::pycdc, {});
        Buffer source;
        PycdcAlternatives alternatives;
        PycdcLayoutMisses misses;
        const auto try_layout = [&](PycdcLayout layout, std::span<const PycdcScopeLayout> scoped,
                                    VerificationMiss& miss) {
            try {
                init_pycdc();
                const auto fast = _pycdc->decompile(decompilation_input, layout, &alternatives, scoped);
                source.assign(fast.begin(), fast.end());
                if (std::ranges::any_of(source, [](std::uint8_t byte) { return byte >= 128; })) {
                    constexpr std::string_view cookie = "# coding: utf-8\n";
                    source.insert(source.begin(), cookie.begin(), cookie.end());
                }
                const auto verification = _python_tools->verify(original, source, &miss);
                if (verification) {
                    tier = verification.stage;
                    return true;
                }
                fast_rejected = true;
            } catch (const std::exception&) {
                // Invalid output can still have a verified alternate layout.
            }
            return false;
        };
        bool accepted = false;
        for (const auto layout : pycdc_layouts) {
            if (!alternatives.allows(layout)) continue;
            if ((accepted = try_layout(layout, {}, misses[static_cast<unsigned>(layout)]))) break;
        }
        if (accepted || try_scoped_pycdc_layouts(alternatives, misses, try_layout)) {
            if (!repaired.empty()) note_decompilation_repair(source);
            if (progress) progress(DecompileStage::complete, {});
            return {.data = std::move(source), .decompilation = Decompilation{Decompiler::pycdc, tier}};
        }
    }
    if (progress) progress(DecompileStage::uncompyle6, {});
    try {
        auto source = _python_tools->decompile(original, &tier);
        if (!repaired.empty()) note_decompilation_repair(source);
        if (progress) progress(DecompileStage::complete, {});
        return {.data = std::move(source), .decompilation = Decompilation{Decompiler::uncompyle6, tier}};
    } catch (VerificationRejected& error) {
        if (!fast_rejected) throw;
        return {error.take_source(), {}, error.what(), ProcessingStage::verify_uncompyle6,
                FailureKind::unverified, ArtifactKind::unverified_source};
    }
}
WorkerResult Worker::compile(Buffer data, const fs::path& script_path)
{
    init_python();
    // Standalone compilation leaves archive-folder metadata empty.
    auto payload = _python_tools->compile(data, "");
    Buffer output(pyc_header.begin(), pyc_header.end());
    output.insert(output.end(), payload.begin(), payload.end());
    auto path = script_path;
    path.replace_extension(".pyc");
    return {std::move(output), std::move(path), {}};
}
WorkerResult Worker::unpack(Buffer data, const fs::path& encrypted_folder,
                            bool force_uncompyle6, const DecompileProgress& progress,
                            std::optional<ProcessingStage> stop_before)
{
    Buffer last_good;
    fs::path path;
    ProcessingStage current = ProcessingStage::complete;
    std::string error;
    const auto step = [&](ProcessingStage stage, auto&& operation) {
        current = stage;
        if (stop_before == stage) {
            error = "recovered intermediate before crashed stage";
            return false;
        }
        if (progress) progress(stage, path);
        try {
            operation();
            return true;
        } catch (const std::exception& failure) {
            error = failure.what();
            return false;
        }
    };
    const auto failed = [&]() {
        const auto artifact = last_good.empty() ? ArtifactKind::none : ArtifactKind::intermediate;
        return WorkerResult{std::move(last_good), path, error, current,
                            FailureKind::failed, artifact};
    };
    if (!step(ProcessingStage::decrypt, [&] {
        if (data.empty()) throw std::runtime_error("empty encrypted input");
        if (data.front() != 'c') {
            const bool marked = data.size() >= 2 &&
                std::ranges::any_of(keys::wrapped_markers, [&data](const auto& marker) {
                    return data[0] == marker[0] && data[1] == marker[1];
                });
            if (!marked)
                throw std::runtime_error("missing encrypted script marker (expected 1D 04 or 15 23)");
            // Rotor decryption; key-derived tables are initialized only once.
            init_rotor();
            _rotor->decrypt(data);
            // Inflate a zlib stream, enforcing the expanded-size limit.
            z_stream stream{};
            if (data.size() > std::numeric_limits<uInt>::max())
                throw std::runtime_error("encrypted input is too large");
            stream.next_in = data.data();
            stream.avail_in = static_cast<uInt>(data.size());
            if (inflateInit(&stream) != Z_OK) throw std::runtime_error("zlib initialization failed");
            struct End { z_stream* stream; ~End() { inflateEnd(stream); } } end{&stream};
            Buffer inflated;
            std::array<std::uint8_t, 32768> chunk;
            int status;
            do {
                stream.next_out = chunk.data();
                stream.avail_out = static_cast<uInt>(chunk.size());
                status = inflate(&stream, Z_NO_FLUSH);
                if (status != Z_OK && status != Z_STREAM_END)
                    throw std::runtime_error("invalid or incomplete encrypted zlib stream");
                const auto produced = chunk.size() - stream.avail_out;
                if (produced > max_payload - inflated.size())
                    throw std::runtime_error("decrypted payload exceeds 64 MiB");
                inflated.insert(inflated.end(), chunk.begin(), chunk.begin() + produced);
            } while (status != Z_STREAM_END);
            if (stream.avail_in) throw std::runtime_error("trailing data after encrypted zlib stream");
            data = std::move(inflated);
            // Remove the partial mask, then restore byte order.
            for (std::size_t i = 0; i < std::min(data.size(), keys::mask_length); ++i)
                data[i] ^= keys::xor_mask;
            std::reverse(data.begin(), data.end());
        }
        if (data.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        marshal::MarshalCode module(data);
        const auto original = module.get_codes().back().filename.value;
        auto script = safe_path(std::string(original.begin(), original.end()));
        script.replace_extension(".py");
        const auto folder = safe_path(text(encrypted_folder), true);
        path = folder / script;
        auto payload = filenames(module, text(folder));
        Buffer checkpoint(pyc_header.begin(), pyc_header.end());
        checkpoint.insert(checkpoint.end(), payload.begin(), payload.end());
        last_good = std::move(checkpoint);
        data = Buffer{};
    })) return failed();

    if (!step(ProcessingStage::deobfuscate, [&] {
        auto payload = nxscriptpp::deobfuscate(marshal_payload(last_good));
        Buffer output(pyc_header.begin(), pyc_header.end());
        output.insert(output.end(), payload.begin(), payload.end());
        last_good = std::move(output);
    })) return failed();

    // A replacement process can rebuild this checkpoint without re-entering
    // either native decompiler (or its verifier) after a terminal crash.
    if (stop_before) {
        current = *stop_before;
        error = "recovered bytecode before crashed decompiler stage";
        return failed();
    }
    const auto repaired = repair_decompilation_input(last_good);
    const auto& decompilation_input = repaired.empty() ? last_good : repaired;
    Buffer source;
    VerificationStage tier{};
    bool fast_rejected = false;
    std::string fast_failure;
    if (!force_uncompyle6) {
        PycdcAlternatives alternatives;
        PycdcLayoutMisses misses;
        const auto try_layout = [&](PycdcLayout layout, std::span<const PycdcScopeLayout> scoped,
                                    VerificationMiss& miss) {
            const bool rendered = step(ProcessingStage::pycdc, [&] {
                init_pycdc();
                auto candidate = _pycdc->decompile(decompilation_input, layout, &alternatives, scoped);
                source.assign(candidate.begin(), candidate.end());
                if (std::ranges::any_of(source, [](std::uint8_t byte) { return byte >= 128; })) {
                    constexpr std::string_view cookie = "# coding: utf-8\n";
                    source.insert(source.begin(), cookie.begin(), cookie.end());
                }
            });
            if (rendered) {
                bool accepted = false;
                const bool compared = step(ProcessingStage::verify_pycdc, [&] {
                    init_python();
                    const auto verification = _python_tools->verify(marshal_payload(decompilation_input), source, &miss);
                    accepted = static_cast<bool>(verification);
                    if (accepted) tier = verification.stage;
                });
                if (compared && accepted) return true;
                fast_rejected |= compared; // A throw/compile failure is a tool failure.
                if (!compared) fast_failure = error;
            } else {
                fast_failure = error;
            }
            return false;
        };
        bool accepted = false;
        for (const auto layout : pycdc_layouts) {
            if (!alternatives.allows(layout)) continue;
            if ((accepted = try_layout(layout, {}, misses[static_cast<unsigned>(layout)]))) break;
        }
        if (accepted || try_scoped_pycdc_layouts(alternatives, misses, try_layout)) {
            if (!repaired.empty()) note_decompilation_repair(source);
            if (progress) progress(ProcessingStage::complete, path);
            return {.data = std::move(source), .path = path,
                    .decompilation = Decompilation{Decompiler::pycdc, tier}};
        }
    }
    bool fallback_rejected = false;
    if (!step(ProcessingStage::uncompyle6, [&] {
        init_python();
        try {
            // PythonTools includes its literal workaround and native verification.
            source = _python_tools->decompile(marshal_payload(decompilation_input), &tier);
        } catch (VerificationRejected& rejected) {
            fallback_rejected = true;
            source = rejected.take_source();
            throw;
        }
    })) {
        if (!fast_failure.empty()) error = "pycdc: " + fast_failure + "; fallback: " + error;
        if (fallback_rejected) current = ProcessingStage::verify_uncompyle6;
        if (fast_rejected && fallback_rejected)
            return {std::move(source), path, error, current,
                    FailureKind::unverified, ArtifactKind::unverified_source};
        return failed();
    }
    if (!repaired.empty()) note_decompilation_repair(source);
    if (progress) progress(ProcessingStage::complete, path);
    return {.data = std::move(source), .path = path,
            .decompilation = Decompilation{Decompiler::uncompyle6, tier}};
}

WorkerResult Worker::pack(Buffer data, const fs::path& relative_path,
                          const std::optional<fs::path>& script_path,
                          const DecompileProgress& progress,
                          std::optional<ProcessingStage> stop_before)
{
    Buffer last_good;
    fs::path path;
    ProcessingStage current = ProcessingStage::complete;
    std::string error;
    const auto step = [&](ProcessingStage stage, auto&& operation) {
        current = stage;
        if (stop_before == stage) {
            error = "recovered intermediate before crashed stage";
            return false;
        }
        if (progress) progress(stage, path);
        try {
            operation();
            return true;
        } catch (const std::exception& failure) {
            error = failure.what();
            return false;
        }
    };
    const auto failed = [&]() {
        const auto artifact = last_good.empty() ? ArtifactKind::none : ArtifactKind::intermediate;
        return WorkerResult{std::move(last_good), path, error, current,
                            FailureKind::failed, artifact};
    };
    path = relative_path;
    if (!step(ProcessingStage::compile, [&] {
        init_python();
        auto payload = _python_tools->compile(data, "");
        Buffer checkpoint(pyc_header.begin(), pyc_header.end());
        checkpoint.insert(checkpoint.end(), payload.begin(), payload.end());
        last_good = std::move(checkpoint);
        data = Buffer{};
    })) return failed();

    if (!step(ProcessingStage::obfuscate, [&] {
        auto payload = nxscriptpp::obfuscate(marshal_payload(last_good));
        Buffer output(pyc_header.begin(), pyc_header.end());
        output.insert(output.end(), payload.begin(), payload.end());
        last_good = std::move(output);
    })) return failed();

    Buffer compressed;
    if (!step(ProcessingStage::encrypt, [&] {
        const auto payload = marshal_payload(last_good);
        if (payload.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        marshal::MarshalCode module(payload);
        const auto baked = module.get_codes().back().filename.value;
        const std::string metadata(baked.begin(), baked.end());
        const auto folder = safe_path(metadata, true);
        auto script = safe_path(text(script_path ? *script_path : relative_path));
        if (!script_path && !folder.empty()) {
            const auto relative = script.lexically_relative(folder);
            // A tree input includes the folder prefix; a single-file input may not.
            if (!relative.empty() && relative != "." && *relative.begin() != "..") script = relative;
        }
        script.replace_extension(".py");
        auto filename = text(script);
        std::replace(filename.begin(), filename.end(), '/', '\\');
        // Bake the script's path relative to its archive root, in all code objects.
        auto output = filenames(module, filename);
        if (output.size() > max_payload) throw std::runtime_error("payload exceeds 64 MiB");
        // Reverse and mask before zlib compression.
        std::reverse(output.begin(), output.end());
        for (std::size_t i = 0; i < std::min(output.size(), keys::mask_length); ++i)
            output[i] ^= keys::xor_mask;
        uLongf size = compressBound(static_cast<uLong>(output.size()));
        compressed.resize(size);
        if (compress2(compressed.data(), &size, output.data(), static_cast<uLong>(output.size()),
                      Z_BEST_COMPRESSION) != Z_OK)
            throw std::runtime_error("zlib compression failed");
        compressed.resize(size);
        // Rotor encryption uses the same persistent, lazily constructed tool.
        init_rotor();
        _rotor->encrypt(compressed);
        path = folder / archive_name(script);
    })) return failed();
    if (progress) progress(ProcessingStage::complete, path);
    return {std::move(compressed), path, {}};
}

Worker::Worker() = default;

Worker::~Worker()
{
    _python_tools.reset();
    if (_python_loaded)
        Py_Finalize();
}

void Worker::init_python()
{
    if (_python_tools)
        return;
    if (!_python_loaded) {
        Py_FrozenFlag = 1;
        Py_IgnoreEnvironmentFlag = 1;
        Py_NoSiteFlag = 1;
        Py_DontWriteBytecodeFlag = 1;
        // Keep signal handling with the worker process rather than the interpreter.
        Py_InitializeEx(0);
        _python_loaded = true;
    }
    _python_tools = std::make_unique<PythonTools>();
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
    _rotor = std::make_unique<Rotor>(keys::rotor_key);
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
