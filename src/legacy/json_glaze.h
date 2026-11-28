// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// The way into glaze for the legacy importer: util/json_glaze.h, and what
// glaze has to know about the legacy types (legacy/glaze_meta.h). They are
// kept out of util/json_glaze.h so that the core library does not depend on
// the importer's library (#302). A file under src/legacy/ that reads JSON
// includes this header instead of util/json_glaze.h; the glaze_boundary test
// holds both rules. Include it from a .cpp file, never from a header.

#include "legacy/glaze_meta.h" // IWYU pragma: export
#include "util/json_glaze.h"   // IWYU pragma: export
