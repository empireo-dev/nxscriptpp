#!/usr/bin/env python3
"""Generate decoder and encoder opcode tables from the four opcode CSVs.

Usage: python3 tools/generate_opcodes.py /path/to/nxdocs/packaging/scripts
       python3 tools/generate_opcodes.py /path/to/tables --check

Uses only the Python standard library. Generation is a developer step; normal
CMake builds use the checked-in headers and do not need Python or the CSV files.
"""

import argparse
import csv
from dataclasses import dataclass
import hashlib
import io
from pathlib import Path
import re

HAVE_ARGUMENT = 0x5A
DEFAULT_OUTPUT = Path(__file__).resolve().parents[1] / "src/worker/tools/opcode_tables.h"
DEFAULT_ENCODE_OUTPUT = DEFAULT_OUTPUT.with_name("opcode_encode_tables.h")
SCHEMAS = {
    "opdirect": "perm_hex perm_dec stock_hex stock_dec name has_arg source".split(),
    "opfused": "perm_hex perm_dec expands_to stock_hex_list arg source".split(),
    "opprev": "prev_hex prev_dec expands_to stock_hex_list arg source".split(),
    "opindex": "byte_hex byte_dec role status decode source".split(),
}


@dataclass(frozen=True)
class DirectRow:
    encoded: int
    stock: int
    has_argument: bool
    name: str
    source: str


@dataclass(frozen=True)
class Instruction:
    stock: int
    operand_source: str
    operand_value: int
    name: str


@dataclass(frozen=True)
class ExpansionRow:
    encoded: int
    operand_slots: int
    instructions: tuple
    source: str


@dataclass(frozen=True)
class IndexRow:
    byte: int
    role: str
    status: str
    decode: str
    source: str


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_csv(directory, name):
    filename = name + ".csv"
    data = (directory / filename).read_bytes()
    reader = csv.DictReader(io.StringIO(data.decode("utf-8-sig"), newline=""), strict=True)
    require(reader.fieldnames == SCHEMAS[name], f"{filename}: unexpected columns: {reader.fieldnames}")
    result = []
    for row in reader:
        context = f"{filename}:{reader.line_num}"
        require(None not in row and all(value is not None for value in row.values()),
                f"{context}: wrong number of fields")
        result.append((context, row))
    return result, hashlib.sha256(data).hexdigest()


def byte(row, column, context):
    hexadecimal = int(row[column + "_hex"], 16)
    decimal = int(row[column + "_dec"], 10)
    require(0 <= hexadecimal <= 255 and hexadecimal == decimal,
            f"{context}: {column} hex/decimal values disagree or are not bytes")
    return hexadecimal


def load_tables(directory):
    raw = {}
    digests = {}
    for name in SCHEMAS:
        raw[name], digests[name] = read_csv(directory, name)

    index = {}
    roles = {"direct", "fused", "combo-head", "combo-filler"}
    for context, row in raw["opindex"]:
        encoded = byte(row, "byte", context)
        require(encoded not in index, f"{context}: duplicate indexed byte {encoded:#04x}")
        require(row["status"] in {"resolved", "unused"}, f"{context}: unknown index status")
        require((row["status"] == "unused" and row["role"] == "") or
                (row["status"] == "resolved" and row["role"] in roles),
                f"{context}: inconsistent role and status")
        index[encoded] = IndexRow(encoded, row["role"], row["status"], row["decode"], row["source"])
    require(set(index) == set(range(256)), "opindex.csv: must cover every byte exactly once")
    fillers = [entry.byte for entry in index.values() if entry.role == "combo-filler"]
    require(len(fillers) == 1 and fillers[0] >= HAVE_ARGUMENT,
            "opindex.csv: expected exactly one operand-width combo filler")
    filler = fillers[0]
    used = {filler}

    def claim(encoded, role, context):
        require(encoded not in used, f"{context}: duplicate encoded byte {encoded:#04x}")
        require(index[encoded].role == role and index[encoded].status == "resolved",
                f"{context}: role/status disagrees with opindex.csv")
        used.add(encoded)

    direct = {}
    stock_names = {}
    for context, row in raw["opdirect"]:
        encoded, stock = byte(row, "perm", context), byte(row, "stock", context)
        claim(encoded, "direct", context)
        require(stock not in stock_names, f"{context}: duplicate stock opcode {stock:#04x}")
        require(row["has_arg"] in {"yes", "no"}, f"{context}: invalid has_arg")
        has_argument = row["has_arg"] == "yes"
        require((encoded >= HAVE_ARGUMENT) == (stock >= HAVE_ARGUMENT) == has_argument,
                f"{context}: encoded and stock operand widths disagree")
        require(row["name"] and row["source"], f"{context}: missing opcode name or provenance")
        stock_names[stock] = row["name"]
        direct[encoded] = DirectRow(encoded, stock, has_argument, row["name"], row["source"])
    require(len(set(stock_names.values())) == len(stock_names), "opdirect.csv: duplicate stock names")
    extended = [entry for entry in direct.values() if entry.name == "EXTENDED_ARG"]
    require(len(extended) == 1, "opdirect.csv: expected exactly one EXTENDED_ARG")

    expansions = {}
    for table, key, role in (("opfused", "perm", "fused"), ("opprev", "prev", "combo-head")):
        entries = {}
        for context, row in raw[table]:
            encoded = byte(row, key, context)
            claim(encoded, role, context)
            names = row["expands_to"].split(";")
            stocks = [int(value, 16) for value in row["stock_hex_list"].split(";")]
            operands = row["arg"].split(";")
            require(len(names) == len(stocks) == len(operands) and 2 <= len(stocks) <= 3,
                    f"{context}: expansions must have two or three matching instructions/operands")
            instructions, slots = [], []
            for stock, name, specification in zip(stocks, names, operands):
                require(0 <= stock <= 255 and stock_names.get(stock) == name,
                        f"{context}: stock opcode/name disagrees with opdirect.csv")
                require((stock >= HAVE_ARGUMENT) == (specification != "-1"),
                        f"{context}: invalid operand source for {name}")
                if specification == "-1":
                    source, value = "none", 0
                elif re.fullmatch(r"c[0-9]+", specification):
                    source, value = "constant", int(specification[1:])
                    require(value <= 65535, f"{context}: constant operand exceeds 16 bits")
                else:
                    require(re.fullmatch(r"[0-9]+", specification),
                            f"{context}: invalid operand specification {specification!r}")
                    source, value = "slot", int(specification)
                    slots.append(value)
                instructions.append(Instruction(stock, source, value, name))
            require(sorted(slots) == list(range(len(slots))),
                    f"{context}: stream slots must occur exactly once, numbered from zero")
            count = len(slots)
            require((count > 1) == (role == "combo-head") and
                    (count > 0) == (encoded >= HAVE_ARGUMENT),
                    f"{context}: operand slots disagree with expansion role or encoded width")
            require(row["source"], f"{context}: missing provenance")
            entries[encoded] = ExpansionRow(encoded, count, tuple(instructions), row["source"])
        expansions[table] = entries

    require(used == {entry.byte for entry in index.values() if entry.status == "resolved"},
            "opindex.csv: resolved bytes do not match the three decode tables and filler")
    return index, direct, expansions["opfused"], expansions["opprev"], digests, filler, extended[0]


def generate(directory):
    _, direct, fused, previous, digests, filler, extended = load_tables(directory)
    # A single byte-indexed table covers direct substitutions and both fusion forms.
    rows = {
        encoded: (Instruction(row.stock, "slot" if row.has_argument else "none", 0, row.name),)
        for encoded, row in direct.items()
    }
    rows.update((encoded, row.instructions) for table in (fused, previous)
                for encoded, row in table.items())
    max_expansion = max(map(len, rows.values()))
    lines = [
        "// Generated by tools/generate_opcodes.py. Do not edit rows by hand.",
        "// Source CSV SHA-256:",
    ]
    lines.extend(f"// {name}.csv: {digest}" for name, digest in digests.items())
    lines.extend([
        "#pragma once", "", "#include <array>", "#include <cstddef>",
        "#include <cstdint>", "",
        "namespace nxscriptpp::opcode_tables {", "",
        f"inline constexpr std::uint8_t have_argument = 0x{HAVE_ARGUMENT:02x};",
        f"inline constexpr std::uint8_t combo_filler = 0x{filler:02x};",
        f"inline constexpr std::uint8_t stock_extended_arg = 0x{extended.stock:02x};",
        f"inline constexpr std::uint8_t encoded_extended_arg = 0x{extended.encoded:02x};",
        f"inline constexpr std::size_t max_expansion_size = {max_expansion};", "",
        "struct OpcodeRow {",
        "    std::array<std::uint8_t, max_expansion_size> opcodes{};",
        "    std::uint8_t count = 0; // Zero means unused or a bare combo filler.",
        "    // Per replacement: stream operand slot 0/1/2, or -1 for no stream operand.",
        "    // Below have_argument this is ignored; above it, -1 means implicit zero.",
        "    std::array<std::int8_t, max_expansion_size> operand_slots{-1, -1, -1};",
        "};", "",
        "// Index is the encoded opcode. Operand widths follow have_argument in both encodings.",
        "// Slots beyond zero consume the following combo-filler instructions.",
        "inline constexpr std::array<OpcodeRow, 256> decode{{",
    ])
    for encoded in range(256):
        instructions = rows.get(encoded, ())
        if not instructions:
            lines.append(f"    OpcodeRow{{}}, // 0x{encoded:02x}")
            continue
        stocks, slots = [], []
        for instruction in instructions:
            require(instruction.operand_source != "constant" or instruction.operand_value == 0,
                    f"{encoded:#04x}: compact table supports only implicit constant zero")
            stocks.append(f"0x{instruction.stock:02x}")
            slots.append(str(instruction.operand_value if instruction.operand_source == "slot" else -1))
        # Pad explicitly so omitted operand slots cannot be mistaken for slot zero.
        slots.extend(["-1"] * (max_expansion - len(slots)))
        lines.append("    OpcodeRow{{" + ", ".join(stocks) + "}, " + str(len(instructions)) +
                     ", {" + ", ".join(slots) + "}}, " + f"// 0x{encoded:02x}")
    lines.extend(["}};", "", "} // namespace nxscriptpp::opcode_tables", ""])
    return "\n".join(lines)


def generate_encode(directory):
    _, direct, fused, previous, digests, _, _ = load_tables(directory)
    reverse = [256] * 256
    for encoded, row in direct.items():
        reverse[row.stock] = encoded
    candidates = sorted((*fused.values(), *previous.values()),
                        key=lambda row: (row.instructions[0].stock, row.encoded))
    first = [0] * 257
    for row in candidates:
        first[row.instructions[0].stock + 1] += 1
    for i in range(1, len(first)):
        first[i] += first[i - 1]
    lines = [
        "// Generated by tools/generate_opcodes.py. Do not edit rows by hand.",
        "// Source CSV SHA-256:",
    ]
    lines.extend(f"// {name}.csv: {digest}" for name, digest in digests.items())
    lines.extend([
        "#pragma once", "", "#include <array>", "#include <cstdint>", "",
        "namespace nxscriptpp::opcode_tables {", "",
        "inline constexpr std::uint16_t unsupported_opcode = 256;", "",
        "// Stock opcode -> direct encoded opcode; 256 means unsupported.",
        "inline constexpr std::array<std::uint16_t, 256> encode_direct{{",
    ])
    for start in range(0, 256, 8):
        lines.append("    " + ", ".join(f"0x{value:02x}" if value < 256 else "256"
                                       for value in reverse[start:start + 8]) +
                     f", // 0x{start:02x}-0x{start + 7:02x}")
    lines.extend([
        "}};", "",
        "struct Encoding {",
        "    std::uint8_t opcode; // Pattern and operand routing are in decode[opcode].",
        "    std::uint8_t width; // Encoded bytes, excluding any EXTENDED_ARG prefix.",
        "};", "",
        "// Candidates for stock opcode x occupy [first_fused[x], first_fused[x + 1]).",
        "inline constexpr std::array<std::uint16_t, 257> first_fused{{",
    ])
    for start in range(0, len(first), 16):
        lines.append("    " + ", ".join(map(str, first[start:start + 16])) + ",")
    lines.extend(["}};", "", f"inline constexpr std::array<Encoding, {len(candidates)}> encode_fused{{{{"])
    for row in candidates:
        width = 3 * row.operand_slots if row.operand_slots else 1
        lines.append(f"    Encoding{{0x{row.encoded:02x}, {width}}}, // First stock opcode 0x{row.instructions[0].stock:02x}")
    lines.extend(["}};", "", "} // namespace nxscriptpp::opcode_tables", ""])
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tables", type=Path, help="directory containing all four opcode CSVs")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUTPUT, help="generated C++ header")
    parser.add_argument("--encode-out", type=Path, default=DEFAULT_ENCODE_OUTPUT, help="generated encoder header")
    parser.add_argument("--check", action="store_true", help="compare output without writing")
    args = parser.parse_args()
    try:
        outputs = ((args.out, generate(args.tables).encode("utf-8")),
                   (args.encode_out, generate_encode(args.tables).encode("utf-8")))
        require(args.out.resolve() != args.encode_out.resolve(), "output headers must have different paths")
        if args.check:
            for path, result in outputs:
                require(path.read_bytes() == result, f"{path} needs regenerating")
        else:
            for path, result in outputs:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(result)
    except (OSError, UnicodeError, ValueError, csv.Error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
