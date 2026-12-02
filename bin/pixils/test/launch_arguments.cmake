if (NOT DEFINED PIXILS_BIN)
  message(FATAL_ERROR "PIXILS_BIN is required")
endif()

if (NOT DEFINED PIXILS_REPO_ROOT)
  message(FATAL_ERROR "PIXILS_REPO_ROOT is required")
endif()

execute_process(
  COMMAND
    "${CMAKE_COMMAND}" -E env
      SDL_VIDEODRIVER=dummy
      SDL_AUDIODRIVER=dummy
      "${PIXILS_BIN}" "${PIXILS_REPO_ROOT}/bin/pixils/test/assets/arguments.roo"
      --game "levels/level one.edn"
  WORKING_DIRECTORY "${PIXILS_REPO_ROOT}"
  TIMEOUT 1.5
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE error
)

string(FIND "${output}" "[\"--game\" \"levels/level one.edn\"]" args_at)
if (args_at EQUAL -1)
  message(FATAL_ERROR "Launch arguments were not forwarded: ${output} ${error}")
endif()

if (NOT result MATCHES "[Tt]imeout")
  message(FATAL_ERROR "Argument fixture exited before timeout: ${result} ${error}")
endif()
