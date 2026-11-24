#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace nxscriptpp::marshal {

struct StringField {
    std::size_t start;
    std::size_t end;
    std::span<const std::uint8_t> value;
    char kind;
    std::size_t ref;
};

struct CodeFields {
    StringField instructions;
    StringField filename;
    StringField name;
    StringField lines;
};

struct StringChange {
    StringField field;
    std::vector<std::uint8_t> value;
};

// Lossless Python 2.7 marshal view. The caller retains the input for its lifetime.
// Unrelated constants and serialization details are never decoded/re-serialized.
class MarshalCode {
public:
    explicit MarshalCode(std::span<const std::uint8_t> payload);
    const std::vector<CodeFields>& get_codes() const noexcept;
    std::vector<std::uint8_t> replace_strings(std::vector<StringChange> changes) const;

private:
    std::size_t skip(std::size_t size);
    std::uint8_t read_byte();
    std::int32_t read_int();
    std::size_t read_count();
    StringField read(unsigned depth, char expected = '\0');

    std::span<const std::uint8_t> _payload;
    std::size_t _pos = 0;
    std::vector<std::span<const std::uint8_t>> _strings;
    std::vector<StringField> _references;
    std::vector<CodeFields> _codes;
};

} // namespace nxscriptpp::marshal
