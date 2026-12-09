# task-8.10: commit of the build as a C header
# - "+" marks changes not yet committed
# - the header is rewritten only when the text changes
# - inputs: ROOT, the checkout; OUT, the header
execute_process(COMMAND git -C "${ROOT}" rev-parse --short=9 HEAD
                OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE failed)
if(failed OR NOT commit)
  set(commit "unknown")
else()
  execute_process(COMMAND git -C "${ROOT}" diff --quiet HEAD -- RESULT_VARIABLE dirty ERROR_QUIET)
  if(dirty)
    set(commit "${commit}+")
  endif()
endif()
file(WRITE "${OUT}.new" "#define GTASA_3DS_BUILD_ID \"${commit}\"\n")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OUT}.new" "${OUT}")
file(REMOVE "${OUT}.new")
