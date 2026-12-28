# SPDX-License-Identifier: GPL-3.0-or-later

# PRIVACY.md is shown by the Windows installer on a page of its own
# (installer.iss, InfoBeforeFile; #960). Setup reads a file without a byte
# order mark in the system's code page, so a character outside ASCII would
# be shown as something else on that page. This fails for the first line
# that holds one.
#
#   cmake -D FILE=<PRIVACY.md> -P privacy_policy_is_ascii.cmake

if(NOT DEFINED FILE)
    message(FATAL_ERROR "privacy_policy_is_ascii.cmake: FILE is not set")
endif()
file(STRINGS "${FILE}" lines ENCODING UTF-8)
set(number 0)
foreach(line IN LISTS lines)
    math(EXPR number "${number} + 1")
    if(line MATCHES "[^\t -~]")
        message(FATAL_ERROR
            "${FILE}:${number} holds a character outside ASCII, which the Windows "
            "installer would show wrongly:\n${line}")
    endif()
endforeach()
if(number EQUAL 0)
    message(FATAL_ERROR "${FILE} is empty or was not read")
endif()
