#include "protocol.h"
#include "archive/archive_input.h"

#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace nxscriptpp::ipc {
namespace {

class Writer {
public:
    explicit Writer(MessageType type) { integer(static_cast<std::uint8_t>(type), 1); }

    void integer(std::uint64_t value, unsigned width)
    {
        for (unsigned index = 0; index < width; ++index)
            _data.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
    }

    void text(const std::string& value)
    {
        if (value.size() > max_message_size)
            throw std::runtime_error("IPC string is too large");
        integer(value.size(), 4);
        _data.insert(_data.end(), value.begin(), value.end());
    }

    void path(const std::filesystem::path& value)
    {
        const auto utf8 = value.generic_u8string();
        text(std::string(utf8.begin(), utf8.end()));
    }

    Buffer finish()
    {
        if (_data.size() > max_message_size)
            throw std::runtime_error("IPC message is too large");
        Buffer frame;
        const auto size = static_cast<std::uint32_t>(_data.size());
        for (unsigned index = 0; index < 4; ++index)
            frame.push_back(static_cast<std::uint8_t>(size >> (index * 8)));
        frame.insert(frame.end(), _data.begin(), _data.end());
        return frame;
    }

private:
    Buffer _data;
};

class Reader {
public:
    Reader(std::span<const std::uint8_t> data, MessageType type) : _data(data)
    {
        if (integer(1) != static_cast<std::uint8_t>(type))
            throw std::runtime_error("unexpected IPC message type");
    }

    std::uint64_t integer(unsigned width)
    {
        if (_data.size() - _offset < width)
            throw std::runtime_error("truncated IPC field");
        std::uint64_t value = 0;
        for (unsigned index = 0; index < width; ++index)
            value |= std::uint64_t(_data[_offset++]) << (index * 8);
        return value;
    }

    bool boolean()
    {
        const auto value = integer(1);
        if (value > 1)
            throw std::runtime_error("invalid IPC boolean");
        return value != 0;
    }

    std::string text()
    {
        const auto size = integer(4);
        if (size > _data.size() - _offset)
            throw std::runtime_error("truncated IPC string");
        std::string value(reinterpret_cast<const char*>(_data.data() + _offset), size);
        _offset += size;
        return value;
    }

    std::filesystem::path path()
    {
        const auto value = text();
        return std::filesystem::path(std::u8string(value.begin(), value.end()));
    }

    void finish() const
    {
        if (_offset != _data.size())
            throw std::runtime_error("trailing bytes in IPC message");
    }

private:
    std::span<const std::uint8_t> _data;
    std::size_t _offset = 0;
};

} // namespace

Buffer encode_job_frame(const JobWire& job)
{
    Writer writer(MessageType::job);
    writer.integer(job.id, 8);
    writer.integer(static_cast<std::uint8_t>(job.operation), 1);
    writer.path(job.input);
    writer.path(job.input_root);
    writer.path(job.output_root);
    writer.integer(job.overwrite, 1);
    writer.integer(job.script_path.has_value(), 1);
    if (job.script_path)
        writer.path(*job.script_path);
    writer.integer(job.force_uncompyle6, 1);
    writer.path(job.failed_root);
    writer.path(job.unverified_root);
    writer.integer(job.stop_before.has_value(), 1);
    if (job.stop_before) writer.integer(static_cast<std::uint8_t>(*job.stop_before), 1);
    writer.integer(job.archive_payload_size.has_value(), 1);
    if (job.archive_payload_size) writer.integer(*job.archive_payload_size, 4);
    return writer.finish();
}

Buffer encode_result_frame(const ResultWire& result)
{
    Writer writer(MessageType::result);
    writer.integer(result.id, 8);
    writer.integer(result.failure.has_value(), 1);
    if (result.failure) {
        writer.integer(static_cast<std::uint8_t>(result.failure->stage), 1);
        writer.text(result.failure->message);
        writer.integer(static_cast<std::uint8_t>(result.failure->processing_stage), 1);
        writer.integer(static_cast<std::uint8_t>(result.failure->kind), 1);
    }
    writer.integer(result.duration_us, 8);
    writer.path(result.output_path);
    writer.path(result.artifact_path);
    writer.integer(result.skipped, 1);
    writer.integer(result.decompilation.has_value(), 1);
    if (result.decompilation) {
        writer.integer(static_cast<std::uint8_t>(result.decompilation->backend), 1);
        writer.integer(static_cast<std::uint8_t>(result.decompilation->tier), 1);
    }
    return writer.finish();
}

Buffer encode_progress_frame(const ProgressWire& progress)
{
    Writer writer(MessageType::progress);
    writer.integer(progress.id, 8);
    writer.integer(static_cast<std::uint8_t>(progress.stage), 1);
    writer.path(progress.output_path);
    return writer.finish();
}

ProgressWire decode_progress(std::span<const std::uint8_t> payload)
{
    Reader reader(payload, MessageType::progress);
    const auto id = reader.integer(8);
    const auto stage = reader.integer(1);
    if (stage > static_cast<std::uint8_t>(ProcessingStage::write))
        throw std::runtime_error("invalid decompilation stage");
    const auto path = reader.path();
    reader.finish();
    return {id, static_cast<DecompileStage>(stage), path};
}

Buffer encode_stop_frame()
{
    return Writer(MessageType::stop).finish();
}

std::uint32_t decode_frame_size(const FrameHeader& header)
{
    std::uint32_t size = 0;
    for (unsigned index = 0; index < 4; ++index)
        size |= std::uint32_t(header[index]) << (index * 8);
    if (size == 0 || size > max_message_size)
        throw std::runtime_error("invalid IPC frame size");
    return size;
}

MessageType get_message_type(std::span<const std::uint8_t> payload)
{
    if (payload.empty() || payload.front() < 1 || payload.front() > 4)
        throw std::runtime_error("invalid IPC message type");
    return static_cast<MessageType>(payload.front());
}

JobWire decode_job(std::span<const std::uint8_t> payload)
{
    Reader reader(payload, MessageType::job);
    JobWire job;
    job.id = reader.integer(8);
    const auto operation = reader.integer(1);
    if (operation > static_cast<std::uint8_t>(Operation::pack))
        throw std::runtime_error("invalid IPC operation");
    job.operation = static_cast<Operation>(operation);
    job.input = reader.path();
    job.input_root = reader.path();
    job.output_root = reader.path();
    job.overwrite = reader.boolean();
    if (reader.boolean())
        job.script_path = reader.path();
    job.force_uncompyle6 = reader.boolean();
    job.failed_root = reader.path();
    job.unverified_root = reader.path();
    if (reader.boolean()) {
        const auto stage = reader.integer(1);
        if (stage > static_cast<std::uint8_t>(ProcessingStage::write))
            throw std::runtime_error("invalid recovery stage");
        job.stop_before = static_cast<ProcessingStage>(stage);
    }
    if (reader.boolean()) {
        const auto size = reader.integer(4);
        if (job.operation != Operation::unpack || size > max_archive_payload_size)
            throw std::runtime_error("invalid IPC archive payload");
        job.archive_payload_size = static_cast<std::uint32_t>(size);
    }
    reader.finish();
    return job;
}

ResultWire decode_result(std::span<const std::uint8_t> payload)
{
    Reader reader(payload, MessageType::result);
    ResultWire result;
    result.id = reader.integer(8);
    if (reader.boolean()) {
        const auto stage = reader.integer(1);
        if (stage > static_cast<std::uint8_t>(FailureStage::communication))
            throw std::runtime_error("invalid IPC failure stage");
        result.failure = Failure{static_cast<FailureStage>(stage), reader.text()};
        const auto processing_stage = reader.integer(1), kind = reader.integer(1);
        if (processing_stage > static_cast<std::uint8_t>(ProcessingStage::write) ||
            kind > static_cast<std::uint8_t>(FailureKind::unverified))
            throw std::runtime_error("invalid failure detail");
        result.failure->processing_stage = static_cast<ProcessingStage>(processing_stage);
        result.failure->kind = static_cast<FailureKind>(kind);
    }
    result.duration_us = reader.integer(8);
    result.output_path = reader.path();
    result.artifact_path = reader.path();
    result.skipped = reader.boolean();
    if (reader.boolean()) {
        const auto backend = reader.integer(1), tier = reader.integer(1);
        if (backend > static_cast<std::uint8_t>(Decompiler::uncompyle6) ||
            tier > static_cast<std::uint8_t>(VerificationStage::control_flow))
            throw std::runtime_error("invalid decompilation result");
        result.decompilation = Decompilation{static_cast<Decompiler>(backend),
                                             static_cast<VerificationStage>(tier)};
    }
    reader.finish();
    return result;
}

std::optional<Buffer> read_message(std::istream& input)
{
    FrameHeader header;
    input.read(reinterpret_cast<char*>(header.data()), header.size());
    if (input.gcount() == 0 && input.eof() && !input.bad())
        return std::nullopt;
    if (!input || input.gcount() != header.size())
        throw std::runtime_error("truncated IPC frame header");

    Buffer payload(decode_frame_size(header));
    input.read(reinterpret_cast<char*>(payload.data()), payload.size());
    if (!input || input.gcount() != payload.size())
        throw std::runtime_error("truncated IPC frame payload");
    return payload;
}

void write_frame(std::ostream& output, std::span<const std::uint8_t> frame)
{
    output.write(reinterpret_cast<const char*>(frame.data()), frame.size());
    output.flush();
    if (!output)
        throw std::runtime_error("IPC write failed");
}

} // namespace nxscriptpp::ipc
