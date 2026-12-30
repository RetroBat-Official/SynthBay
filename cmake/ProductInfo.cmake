# Identity of the product. This is the only place that defines its name, version, author,
# copyright and descriptions. CMakeLists.txt, Version.rc.in and Product.h.in use them.

# Also the name of the DLL, the executable, the port and the log, and the start of the
# identifiers that Windows sees, see src/core/Identity.h.
set(PRODUCT_NAME "SynthBay")
set(PRODUCT_VERSION "0.2.0")
set(PRODUCT_AUTHOR "${PRODUCT_NAME} contributors")
set(PRODUCT_COPYRIGHT "Copyright (c) 2026 ${PRODUCT_AUTHOR}") # the same line as in LICENSE
set(PRODUCT_DLL_DESCRIPTION "${PRODUCT_NAME} MIDI synthesizer library")
set(PRODUCT_EXE_DESCRIPTION "${PRODUCT_NAME} command-line tool")

# A port name has 23 characters or fewer. A port id keeps only letters, digits, '-' and '_',
# and one version of Windows also removes the capital X.
string(LENGTH "${PRODUCT_NAME}" name_length)
if(NOT PRODUCT_NAME MATCHES "^[A-Za-z][A-Za-z0-9]*$" OR PRODUCT_NAME MATCHES "X" OR name_length GREATER 23)
    message(FATAL_ERROR
        "PRODUCT_NAME is \"${PRODUCT_NAME}\". It must have 1 to 23 letters and digits, "
        "start with a letter and contain no capital X."
    )
endif()

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../LICENSE" license_copyright REGEX "^Copyright ")
if(NOT license_copyright STREQUAL PRODUCT_COPYRIGHT)
    message(FATAL_ERROR
        "LICENSE and PRODUCT_COPYRIGHT are different:\n"
        "  ${license_copyright}\n"
        "  ${PRODUCT_COPYRIGHT}"
    )
endif()
