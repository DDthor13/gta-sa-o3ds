# Embed current git commit hash into a generated C header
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
# Embed SemVer 2.0.0 version string for release update checks
set(version_file "${ROOT}/port/3ds/VERSION")
if(DEFINED GTASA_3DS_VERSION AND NOT "${GTASA_3DS_VERSION}" STREQUAL "")
  set(version "${GTASA_3DS_VERSION}")
elseif(EXISTS "${version_file}")
  file(READ "${version_file}" version)
  string(STRIP "${version}" version)
else()
  set(version "0.0.0")
endif()
# Mark custom-branded builds so in-menu updates warn about stock artwork replacement.
set(custom_branding 0)
if(DEFINED GTASA_3DS_CUSTOM_BRANDING AND GTASA_3DS_CUSTOM_BRANDING)
  set(custom_branding 1)
endif()
file(WRITE "${OUT}.new" "#define GTASA_3DS_BUILD_ID \"${commit}\"\n#define GTASA_3DS_VERSION \"${version}\"\n#define GTASA_3DS_CUSTOM_BRANDING ${custom_branding}\n")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OUT}.new" "${OUT}")
file(REMOVE "${OUT}.new")
