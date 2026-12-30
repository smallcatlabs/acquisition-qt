# SPDX-License-Identifier: GPL-3.0-or-later

# The two modes of the `acquisition` executable that talk to an Acquisition
# that is running (src/control/controlclient.h, #930), run as an agent runs
# them: through pipes, with no Acquisition running on the data directory.
#
#   cmake -D ACQUISITION=<acquisition> -D OUT=<a directory to write in>
#         -P control_modes.cmake
#
# What they print must arrive through the pipes on every platform, also on
# Windows, where the executable has no console. With an application that
# answers, the tools are the scenarios' (`check control <tool>`).

foreach(name ACQUISITION OUT)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "control_modes.cmake: ${name} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE "${OUT}")
file(MAKE_DIRECTORY "${OUT}")
# No data directory of anybody's: one that is not there.
set(data "${OUT}/no-acquisition-runs-here")

function(run expected_code)
    execute_process(COMMAND "${ACQUISITION}" ${ARGN}
        OUTPUT_VARIABLE printed
        ERROR_VARIABLE said
        RESULT_VARIABLE code
        TIMEOUT 60)
    if(NOT code EQUAL expected_code)
        message(FATAL_ERROR
            "acquisition ${ARGN} ended with ${code}, not ${expected_code}.\n"
            "Standard output:\n${printed}\nStandard error:\n${said}")
    endif()
    set(printed "${printed}" PARENT_SCOPE)
    set(said "${said}" PARENT_SCOPE)
endfunction()

function(expect text pattern what)
    if(NOT text MATCHES "${pattern}")
        message(FATAL_ERROR "${what} does not hold `${pattern}`:\n${text}")
    endif()
endfunction()

# A tool, with nothing that answers: said in one sentence on standard error,
# with an exit status of its own.
run(3 control status --data-dir "${data}")
expect("${said}" "^Nothing answers for the data directory [^\n]*no-acquisition-runs-here: [^\n]*\n$"
    "Standard error of `control status`")
if(NOT printed STREQUAL "")
    message(FATAL_ERROR "`control status` printed where nothing answered:\n${printed}")
endif()

# No tool: the help, from the table of the tools.
run(0 control)
expect("${printed}" "\n  status \\(looks\\): " "The help")
expect("${printed}" "\n  close_search \\(acts\\): [^\n]*\n      name \\(string, required\\): " "The help")
expect("${printed}" "\n  items \\(looks\\): [^\n]*\n      items \\(object\\): [^\n]*\n      places \\(object\\): [^\n]*\n      search \\(object\\): [^\n]*\n      detail \\(string\\): " "The help")
# `show` of 0.20 is `items` with an `id` under `items`, and `detail` (#985,
# #995).
if(printed MATCHES "\n  show \\(")
    message(FATAL_ERROR "The help lists a tool `show`:\n${printed}")
endif()
expect("${printed}" "\n  refresh \\(acts\\): [^\n]*\n      places \\(object\\): [^\n]*\n      lists_only \\(boolean\\): " "The help")
expect("${printed}" "\n  check \\(acts\\): [^\n]*\n      places \\(object, required\\): " "The help")
expect("${printed}" "\n  1  the tool answered that it could not do what was asked\n" "The help")
expect("${printed}" "\n  3  nothing answers for the data directory\n" "The help")
expect("${printed}" "\n  4  Acquisition took the call and did not answer it: whether it was done is\n     not known\n"
    "The help")
# Its example is quoted for the shells of the system (#944).
if(CMAKE_HOST_WIN32)
    expect("${printed}" "\n  acquisition control help [^\n]*    Command Prompt\n" "The help")
    expect("${printed}" "\n  acquisition control help [^\n]*    PowerShell before 7\\.3\n" "The help")
else()
    expect("${printed}" "\n  acquisition control help '{\"topic\": \"items\"}'\n" "The help")
endif()

# What is not a tool, and what is not an argument.
# Said in a few lines, with the names of the tools and where the help is: the
# help itself is long, and an agent that mistyped a name reads all it is sent.
run(2 control nonesuch --data-dir "${data}")
expect("${said}" "^acquisition: there is no tool `nonesuch`\n" "Standard error of `control nonesuch`")
expect("${said}" "\nThe tools are `status`, `places`, [^\n]*`searches`, [^\n]*`help`\\.[^\n]*\n$"
    "Standard error of `control nonesuch`")
run(2 control status "not json" --data-dir "${data}")
expect("${said}" "the arguments are not a JSON object" "Standard error of `control status`")
foreach(mistake nonesuch "status;not json")
    run(2 control ${mistake} --data-dir "${data}")
    if(said MATCHES "\\(looks\\)")
        message(FATAL_ERROR "`control ${mistake}` printed the whole help:\n${said}")
    endif()
endforeach()

# `control` and `mcp` are modes only as the first word. After an option, and
# for a word that is neither, the application refuses the command line as it
# refuses an option it does not know, and does not start (#943): a script or
# an agent's client that writes `--data-dir` first is told so in two lines,
# and gets no window, lock or login of its own.
foreach(mistake "--data-dir;${data};control;status" "--data-dir;${data};mcp" "contrl;status;--data-dir;${data}")
    run(2 ${mistake})
    expect("${said}" "^acquisition: `(control|mcp|contrl)` is not understood here[^\n]*\n" "Standard error of `${mistake}`")
    expect("${said}" "\nUsage: acquisition control \\[<tool> \\[<arguments>\\]\\] \\[--data-dir <directory>\\]\n$"
        "Standard error of `${mistake}`")
    if(NOT printed STREQUAL "")
        message(FATAL_ERROR "`${mistake}` printed on standard output:\n${printed}")
    endif()
endforeach()

# `help` is answered from the table of the tools, as the list of them is: it
# needs no Acquisition. Without a topic it lists the topics, which are the
# tools and their arguments; with one it says that tool or argument in full.
run(0 control help --data-dir "${data}")
expect("${printed}" "`items`" "The topics of `control help`")
expect("${printed}" "`places`" "The topics of `control help`")
expect("${printed}" "`filters`" "The topics of `control help`")
run(0 control help "{\"topic\": \"items\"}" --data-dir "${data}")
expect("${printed}" "^items \\(looks\\): " "`control help` of a tool")
expect("${printed}" "`matched_nothing` holds" "`control help` of a tool")
expect("${printed}" "\n  search \\(object\\): [^\n]*The site's older, short links" "`control help` of a tool")
# One topic is a tool and an argument: `places` lists places, and selects them
# in every tool that takes them. The topic says the tool, and under it, as
# under every tool, its arguments in full.
run(0 control help "{\"topic\": \"places\"}" --data-dir "${data}")
expect("${printed}" "^places \\(looks\\): [^\n]*\n  places \\(object\\): [^\n]*The values of one key are alternatives[^\n]*\n  limit \\(integer\\): "
    "`control help` of the tool and the argument `places`")
run(0 control help "{\"topic\": \"search\"}" --data-dir "${data}")
expect("${printed}" "^search \\(object\\): [^\n]*The site's older, short links"
    "`control help` of an argument")
run(1 control help "{\"topic\": \"nonesuch\"}" --data-dir "${data}")
expect("${printed}" "there is no topic `nonesuch`: the topics are `status`" "`control help` of no topic")
# One topic is not of the table: the filters a search can ask are those of
# the running application, with its game data (#985). So that topic is asked
# of the application as a tool is, and here nothing answers.
run(3 control help "{\"topic\": \"filters\"}" --data-dir "${data}")
expect("${said}" "^Nothing answers for the data directory [^\n]*no-acquisition-runs-here: [^\n]*\n$"
    "Standard error of `control help` of the filters")
expect("${printed}" "^$" "Standard output of `control help` of the filters")
# An argument it does not have is refused here as the application refuses one
# of any tool, and not taken for a call without a topic.
run(1 control help "{\"topci\": \"items\"}" --data-dir "${data}")
expect("${printed}" "^help has no argument `topci`: it takes `topic`\n$" "`control help` of a misspelled argument")

# The MCP server lists its tools without an application, and a call says in
# its answer that nothing answers.
set(meta "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}")
file(WRITE "${OUT}/requests.jsonl"
    "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{${meta}}}\n"
    "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"status\",${meta}}}\n"
    "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"help\",\"arguments\":{\"topic\":\"limit\"},${meta}}}\n")
execute_process(COMMAND "${ACQUISITION}" mcp --data-dir "${data}"
    INPUT_FILE "${OUT}/requests.jsonl"
    OUTPUT_VARIABLE printed
    ERROR_VARIABLE said
    RESULT_VARIABLE code
    TIMEOUT 60)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "acquisition mcp ended with ${code}:\n${printed}\n${said}")
endif()
string(REPLACE "\r" "" printed "${printed}")
# The list is answered when it is read. Each call is made on a thread of its
# own, so the two are answered in either order, which their ids tell apart
# (#985); each answer is a line, whole.
expect("${printed}" "^{[^\n]*\"id\":1,[^\n]*\"name\":\"status\"[^\n]*}\n{[^\n]*\"id\":[23],[^\n]*}\n{[^\n]*\"id\":[23],[^\n]*}\n$"
    "What `mcp` printed")
expect("${printed}" "\"required\":\\[\"name\"\\]" "The schema of `close_search` in what `mcp` printed")
if(printed MATCHES "\"name\":\"show\"")
    message(FATAL_ERROR "`mcp` lists a tool `show`:\n${printed}")
endif()
expect("${printed}" "\"required\":\\[\"places\",\"checked\"\\]"
    "The schema of `check` in what `mcp` printed")
expect("${printed}" "\"isError\":true[^\n]*\"id\":2|\"id\":2[^\n]*\"isError\":true" "The call's answer")
expect("${printed}" "Nothing answers for the data directory" "The call's answer")
expect("${printed}" "\"isError\":false[^\n]*\"id\":3|\"id\":3[^\n]*\"isError\":false" "The answer of `help`")

# The list of the tools is what an agent carries through every session,
# whether it calls a tool or not, so it says each tool and argument shortly
# and `help` says the rest when asked. It was 23 KB when it said everything.
string(REGEX MATCH "^[^\n]*" listed "${printed}")
string(LENGTH "${listed}" size)
if(size GREATER 12000)
    message(FATAL_ERROR "The list of the tools is ${size} bytes, over 12000: what a description "
        "says beyond what a call needs belongs in `help` (ControlTool::description).")
endif()

if(EXISTS "${data}")
    message(FATAL_ERROR "A mode made the data directory ${data}: it is the application's to make")
endif()
