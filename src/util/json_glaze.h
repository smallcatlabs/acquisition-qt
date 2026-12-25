// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// The one way into glaze. Every file that reads or writes JSON with glaze
// includes this header, and no other file includes a glaze header.
//
// It brings glaze itself, the support for Qt's types (util/glaze_qt.h), and
// what glaze has to know about this project's own types (the glaze_meta.h
// files, and Credential below). Those last declarations are why there is only
// one way in: glaze reflects a struct it has been told nothing about, so a
// file that included glaze without them would compile and quietly use other
// keys. The glaze_boundary test fails when a file goes around this header.
//
// The legacy importer's types are not here: they have their own way in,
// legacy/json_glaze.h, which only the importer's library uses (#302).
//
// It is expensive to include (about half a gigabyte and two seconds of
// compile, #476). Include it from a .cpp file, never from a header.

#include "poe/types/glaze_meta.h" // IWYU pragma: export
#include "util/credential.h"
#include "util/glaze_qt.h" // IWYU pragma: export

namespace glz {

    // A Credential is the plain string it holds.

    template<>
    struct from<JSON, Credential>
    {
        template<auto Opts>
        static void op(Credential &value, auto &&...args)
        {
            QString str;
            parse<JSON>::op<Opts>(str, std::forward<decltype(args)>(args)...);
            value = Credential(std::move(str));
        }
    };

    template<>
    struct to<JSON, Credential>
    {
        template<auto Opts>
        static void op(const Credential &value, auto &&...args)
        {
            serialize<JSON>::op<Opts>(value.reveal(), std::forward<decltype(args)>(args)...);
        }
    };

} // namespace glz
