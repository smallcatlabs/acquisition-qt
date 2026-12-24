// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/gunzip.h"

#include <QtEndian>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace {

    // Not MAX_INPUT, which is a macro of Linux.
    constexpr qsizetype MOST_IN = 64 * 1024;
    constexpr qsizetype MOST_OUT = 32 * 1024;

    // Reads the bits of the bytes given, the lowest of a byte first. Past the
    // end every bit is 0 and `ended` is set, which every loop here checks.
    struct BitReader
    {
        const QByteArray &bytes;
        qsizetype position = 0; // in bits
        bool ended = false;

        quint32 Bits(int count)
        {
            quint32 value = 0;
            for (int i = 0; i < count; ++i, ++position) {
                if (position / 8 >= bytes.size()) {
                    ended = true;
                    return 0;
                }
                const auto byte = static_cast<quint8>(bytes[position / 8]);
                value |= quint32{(byte >> (position % 8)) & 1u} << i;
            }
            return value;
        }
        void ToByteBoundary() { position = (position + 7) / 8 * 8; }
    };

    // A Huffman code as deflate sends it: only how long each symbol's code
    // is. The codes of one length are consecutive, in the symbols' order.
    struct HuffmanCode
    {
        std::array<int, 16> count{}; // how many codes there are of each length
        std::vector<int> symbols;    // by code
        bool valid = true;

        explicit HuffmanCode(std::span<const quint8> lengths)
        {
            for (int length = 1; length < 16; ++length) {
                for (size_t symbol = 0; symbol < lengths.size(); ++symbol) {
                    if (lengths[symbol] == length) {
                        ++count[length];
                        symbols.push_back(static_cast<int>(symbol));
                    }
                }
            }
            int free = 1;
            for (int length = 1; length < 16; ++length) {
                free = free * 2 - count[length];
                if (free < 0) { // more codes than fit in their lengths
                    valid = false;
                    return;
                }
            }
        }

        // The next symbol, or -1 when the bits are no code.
        int Next(BitReader &in) const
        {
            int code = 0;
            int first = 0;
            int index = 0;
            for (int length = 1; length < 16; ++length) {
                code |= static_cast<int>(in.Bits(1));
                if (in.ended) {
                    return -1;
                }
                if (code - first < count[length]) {
                    return symbols[index + code - first];
                }
                index += count[length];
                first = (first + count[length]) * 2;
                code *= 2;
            }
            return -1;
        }
    };

    bool InflateStored(BitReader &in, QByteArray &out)
    {
        in.ToByteBoundary();
        const quint32 length = in.Bits(16);
        const quint32 complement = in.Bits(16);
        const qsizetype start = in.position / 8;
        if (in.ended || (length != (complement ^ 0xffffu)) || (length > in.bytes.size() - start)
            || (length > MOST_OUT - out.size())) {
            return false;
        }
        out.append(in.bytes.sliced(start, length));
        in.position += qsizetype{length} * 8;
        return true;
    }

    bool InflateCodes(BitReader &in,
                      const HuffmanCode &literals,
                      const HuffmanCode &distances,
                      QByteArray &out)
    {
        static constexpr std::array<int, 29> LENGTH_BASE{3,   4,   5,   6,   7,  8,  9,  10,
                                                         11,  13,  15,  17,  19, 23, 27, 31,
                                                         35,  43,  51,  59,  67, 83, 99, 115,
                                                         131, 163, 195, 227, 258};
        static constexpr std::array<int, 29> LENGTH_BITS{0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                                         1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                                         4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr std::array<int, 30> DISTANCE_BASE{1,    2,    3,    4,     5,     7,
                                                           9,    13,   17,   25,    33,    49,
                                                           65,   97,   129,  193,   257,   385,
                                                           513,  769,  1025, 1537,  2049,  3073,
                                                           4097, 6145, 8193, 12289, 16385, 24577};

        if (!literals.valid || !distances.valid) {
            return false;
        }
        while (true) {
            const int symbol = literals.Next(in);
            if (symbol == 256) {
                return true;
            }
            if ((symbol < 0) || (symbol > 285) || (out.size() >= MOST_OUT)) {
                return false;
            }
            if (symbol < 256) {
                out.append(static_cast<char>(symbol));
                continue;
            }
            const int length = LENGTH_BASE[symbol - 257]
                               + static_cast<int>(in.Bits(LENGTH_BITS[symbol - 257]));
            const int code = distances.Next(in);
            if ((code < 0) || (code > 29)) {
                return false;
            }
            const int distance = DISTANCE_BASE[code]
                                 + static_cast<int>(in.Bits(std::max(0, code / 2 - 1)));
            if (in.ended || (distance > out.size()) || (length > MOST_OUT - out.size())) {
                return false;
            }
            // One at a time: the copy can run into what it has just written.
            for (int i = 0; i < length; ++i) {
                out.append(out.at(out.size() - distance));
            }
        }
    }

    bool InflateFixed(BitReader &in, QByteArray &out)
    {
        std::array<quint8, 288> literals;
        std::fill_n(literals.begin(), 144, quint8{8});
        std::fill_n(literals.begin() + 144, 112, quint8{9});
        std::fill_n(literals.begin() + 256, 24, quint8{7});
        std::fill_n(literals.begin() + 280, 8, quint8{8});
        std::array<quint8, 30> distances;
        distances.fill(5);
        return InflateCodes(in, HuffmanCode(literals), HuffmanCode(distances), out);
    }

    bool InflateDynamic(BitReader &in, QByteArray &out)
    {
        static constexpr std::array<int, 19>
            ORDER{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

        const size_t literals = in.Bits(5) + 257;
        const size_t distances = in.Bits(5) + 1;
        const size_t length_codes = in.Bits(4) + 4;
        std::array<quint8, 19> code_lengths{};
        for (size_t i = 0; i < length_codes; ++i) {
            code_lengths[ORDER[i]] = static_cast<quint8>(in.Bits(3));
        }
        const HuffmanCode code(code_lengths);
        if (in.ended || !code.valid) {
            return false;
        }
        // The lengths of both codes, one after the other. 16 repeats the last
        // of them; 17 and 18 are runs of 0.
        std::vector<quint8> lengths;
        while (lengths.size() < literals + distances) {
            const int symbol = code.Next(in);
            if ((symbol < 0) || ((symbol == 16) && lengths.empty())) {
                return false;
            }
            if (symbol < 16) {
                lengths.push_back(static_cast<quint8>(symbol));
            } else if (symbol == 16) {
                lengths.insert(lengths.end(), 3 + in.Bits(2), quint8{lengths.back()});
            } else {
                lengths.insert(lengths.end(), symbol == 17 ? 3 + in.Bits(3) : 11 + in.Bits(7), 0);
            }
        }
        if (in.ended || (lengths.size() > literals + distances)) {
            return false;
        }
        const std::span<const quint8> all(lengths);
        return InflateCodes(in,
                            HuffmanCode(all.first(literals)),
                            HuffmanCode(all.subspan(literals)),
                            out);
    }

    quint32 Crc32(const QByteArray &bytes)
    {
        quint32 crc = 0xffffffffu;
        for (const char byte : bytes) {
            crc ^= static_cast<quint8>(byte);
            for (int bit = 0; bit < 8; ++bit) {
                crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
            }
        }
        return ~crc;
    }

    // The header, whose optional fields say nothing about the content.
    bool SkipHeader(BitReader &in)
    {
        const bool gzip = (in.Bits(16) == 0x8b1f) && (in.Bits(8) == 8);
        const quint32 flags = in.Bits(8);
        in.Bits(32); // time
        in.Bits(16); // extra flags, operating system
        if (!gzip || (flags & 0xe0)) {
            return false;
        }
        if (flags & 0x04) { // extra field
            in.position += qsizetype{in.Bits(16)} * 8;
        }
        for (const quint32 text : {0x08u, 0x10u}) { // file name, comment
            while ((flags & text) && (in.Bits(8) != 0)) {
            }
        }
        if (flags & 0x02) { // checksum of the header
            const QByteArray header = in.bytes.left(in.position / 8);
            if (in.Bits(16) != (Crc32(header) & 0xffff)) {
                return false;
            }
        }
        return !in.ended;
    }

} // namespace

std::optional<QByteArray> Util::Gunzip(const QByteArray &gzip)
{
    BitReader in{gzip};
    if ((gzip.size() > MOST_IN) || !SkipHeader(in)) {
        return std::nullopt;
    }
    QByteArray out;
    bool last = false;
    while (!last) {
        last = in.Bits(1);
        const quint32 type = in.Bits(2);
        const bool inflated = !in.ended
                              && ((type == 0)   ? InflateStored(in, out)
                                  : (type == 1) ? InflateFixed(in, out)
                                  : (type == 2) ? InflateDynamic(in, out)
                                                : false);
        if (!inflated) {
            return std::nullopt;
        }
    }
    in.ToByteBoundary();
    const quint32 crc = in.Bits(32);
    const quint32 size = in.Bits(32);
    if (in.ended || (in.position / 8 != gzip.size()) || (crc != Crc32(out))
        || (size != out.size())) {
        return std::nullopt;
    }
    return out;
}

QByteArray Util::Gzip(const QByteArray &bytes)
{
    const auto word = [](quint32 value) {
        const quint32 little = qToLittleEndian(value);
        return QByteArray(reinterpret_cast<const char *>(&little), sizeof little);
    };
    // qCompress gives the length in four bytes and then the same deflate data
    // in a zlib wrapper: two bytes before it, four after it.
    return QByteArray::fromHex("1f8b0800000000000003") + qCompress(bytes).sliced(6).chopped(4)
           + word(Crc32(bytes)) + word(static_cast<quint32>(bytes.size()));
}
