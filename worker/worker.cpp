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

Buffer filenames(const marshal::MarshalCode& module, const std::string& name)
{
    std::vector<marshal::StringChange> changes;
    changes.reserve(module.get_codes().size());
    for (const auto& code : module.get_codes())
        changes.push_back({code.filename, Buffer(name.begin(), name.end())});
    return module.replace_strings(std::move(changes));
}

std::string archive_name(fs::path path)
{
    auto name = text(path);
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
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << hash << ".enc";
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
    const auto original = std::span<const std::uint8_t>(bytecode).subspan(8);
    if (!force_uncompyle6) {
        // Notify before entering native code. IPC failures must escape this catch.
        if (progress) progress(DecompileStage::pycdc);
        std::optional<Buffer> accepted;
        try {
            init_pycdc();
            const auto fast = _pycdc->decompile(bytecode);
            Buffer source(fast.begin(), fast.end());
            if (std::ranges::any_of(source, [](std::uint8_t byte) { return byte >= 128; })) {
                constexpr std::string_view cookie = "# coding: utf-8\n";
                source.insert(source.begin(), cookie.begin(), cookie.end());
            }
            if (_python_tools->verify(original, source))
                accepted = std::move(source);
        } catch (const std::exception&) {
            // Backend errors and invalid generated source select the fallback.
        }
        if (accepted) {
            if (progress) progress(DecompileStage::complete);
            return {std::move(*accepted), {}, {}};
        }
    }
    if (progress) progress(DecompileStage::uncompyle6);
    auto source = _python_tools->decompile(original);
    const auto verification = _python_tools->verify(original, source);
    if (!verification) {
        const auto status = verification.status == VerificationStatus::inconclusive
            ? "inconclusive" : "failed";
        throw std::runtime_error(std::string("verification ") + status +
            " after uncompyle6: " + verification.reason + "; investigate this file");
    }
    if (progress) progress(DecompileStage::complete);
    return {std::move(source), {}, {}};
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
WorkerResult Worker::unpack(Buffer, const fs::path&) { return {{}, {}, "draft: unpack command flow is not implemented"}; }
WorkerResult Worker::pack(Buffer, const fs::path&, const std::optional<fs::path>&) { return {{}, {}, "draft: pack command flow is not implemented"}; }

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
