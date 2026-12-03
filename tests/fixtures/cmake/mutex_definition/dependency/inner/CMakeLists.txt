# SPDX-License-Identifier: GPL-3.0-or-later

# A directory of the dependency's own, as crashpad's are of sentry-native's.
if(CASE STREQUAL "inner")
    # A directory that sets its definitions afresh drops the one it was given.
    set_property(DIRECTORY PROPERTY COMPILE_DEFINITIONS "")
endif()
