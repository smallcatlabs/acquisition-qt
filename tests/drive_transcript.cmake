# SPDX-License-Identifier: GPL-3.0-or-later

# The loop acq_drive promises (tests/acq_drive.cpp): the transcript of a
# session is a scenario file.
#
#   cmake -D ACQ_DRIVE=<acq_drive> -D ACQ_TESTS=<acq_tests>
#         -D SCENARIO=<a scenario file> -D OUT=<a directory to write in>
#         -P drive_transcript.cmake
#
# A scenario file is piped into acq_drive, which drops its expected lines and
# prints what is shown now in their place. What it records must be the file
# again, line for line, and must run green as a scenario. Then a session with
# lines that cannot be done: each is told so in a comment, and it goes on. One
# of them is a `setting` whose key is mistyped, which would else be written
# and read by nothing (#1025).

foreach(name ACQ_DRIVE ACQ_TESTS SCENARIO OUT)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "drive_transcript.cmake: ${name} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE "${OUT}")
file(MAKE_DIRECTORY "${OUT}")

set(record "${OUT}/transcript.scenario")
execute_process(COMMAND "${ACQ_DRIVE}" --record "${record}"
    INPUT_FILE "${SCENARIO}"
    OUTPUT_VARIABLE printed
    RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "acq_drive ended with ${code} on ${SCENARIO}:\n${printed}")
endif()
file(READ "${SCENARIO}" expected)
file(READ "${record}" recorded)
foreach(text expected recorded printed)
    string(REPLACE "\r" "" ${text} "${${text}}")
endforeach()
if(NOT recorded STREQUAL expected)
    message(FATAL_ERROR
        "The transcript of ${SCENARIO} typed into acq_drive is not the file again. "
        "Recorded:\n${recorded}")
endif()
if(NOT printed STREQUAL recorded)
    message(FATAL_ERROR "acq_drive printed one transcript and recorded another:\n${printed}")
endif()
execute_process(COMMAND "${ACQ_TESTS}" scenario "${record}"
    OUTPUT_VARIABLE said ERROR_VARIABLE said
    RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "The transcript does not run as a scenario:\n${said}")
endif()

file(WRITE "${OUT}/typed.txt"
    "setting shop_autoupdat true\nstart\nselect Viper Suit\nfly to the moon\nhelp\ncheck session\n")
execute_process(COMMAND "${ACQ_DRIVE}"
    INPUT_FILE "${OUT}/typed.txt"
    OUTPUT_VARIABLE printed
    RESULT_VARIABLE code)
string(REPLACE "\r" "" printed "${printed}")
foreach(line
        "# not done: setting shop_autoupdat true\n# ! settings.ini has no key `shop_autoupdat`"
        "# not done: select Viper Suit\n# ! nobody has logged in yet\n"
        "# not done: fly to the moon\n# ! no such word"
        "#   check <what> - "
        "check session\n  | (no session)\n")
    string(FIND "${printed}" "${line}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "A session with lines that cannot be done lacks:\n${line}\nin:\n${printed}")
    endif()
endforeach()
if(NOT code EQUAL 1)
    message(FATAL_ERROR "A session with lines that were not done ended with ${code}, not 1")
endif()

# The same lines as a file: the scenario fails at the first that cannot be
# done, which is the mistyped key, and names the line and the key.
execute_process(COMMAND "${ACQ_TESTS}" scenario "${OUT}/typed.txt"
    OUTPUT_VARIABLE said ERROR_VARIABLE said
    RESULT_VARIABLE code)
string(REPLACE "\r" "" said "${said}")
set(line "typed.txt:1: setting shop_autoupdat true\nsettings.ini has no key `shop_autoupdat`")
string(FIND "${said}" "${line}" at)
if(at EQUAL -1 OR NOT code EQUAL 1)
    message(FATAL_ERROR
        "A scenario with a mistyped setting ended with ${code} and lacks:\n${line}\nin:\n${said}")
endif()
