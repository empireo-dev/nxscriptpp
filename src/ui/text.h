#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
namespace nxscriptpp::ui {
std::string path_text(const std::filesystem::path& path);
std::string clean_text(std::string_view text);
std::size_t columns(std::string_view text);
std::string fit(std::string_view text, std::size_t width, bool unicode = true);
std::vector<std::string> wrap(std::string_view text, std::size_t width);
}
