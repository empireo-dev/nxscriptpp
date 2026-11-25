#pragma once

#include "job_wire.h"
#include "decompile_stage.h"
#include "result_wire.h"

#include <array>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <span>
#include <vector>

namespace nxscriptpp::ipc {

using Buffer = std::vector<std::uint8_t>;
using FrameHeader = std::array<std::uint8_t, 4>;
inline constexpr std::uint32_t max_message_size = 1024 * 1024;

enum class MessageType : std::uint8_t { job = 1, result = 2, stop = 3, progress = 4 };

// Encoders return the complete frame: little-endian uint32 length + payload.
Buffer encode_job_frame(const JobWire& job);
Buffer encode_result_frame(const ResultWire& result);
Buffer encode_stop_frame();
struct ProgressWire { std::uint64_t id; DecompileStage stage; std::filesystem::path output_path; };
Buffer encode_progress_frame(const ProgressWire& progress);
ProgressWire decode_progress(std::span<const std::uint8_t> payload);

std::uint32_t decode_frame_size(const FrameHeader& header);
MessageType get_message_type(std::span<const std::uint8_t> payload);
JobWire decode_job(std::span<const std::uint8_t> payload);
ResultWire decode_result(std::span<const std::uint8_t> payload);

// Only EOF before a new frame is a normal disconnect; partial frames are errors.
std::optional<Buffer> read_message(std::istream& input);
void write_frame(std::ostream& output, std::span<const std::uint8_t> frame);

} // namespace nxscriptpp::ipc
