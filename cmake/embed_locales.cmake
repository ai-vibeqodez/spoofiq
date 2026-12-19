if(NOT DEFINED LOCALE_DIR OR NOT DEFINED OUTPUT_FILE)
    message(FATAL_ERROR "embed_locales.cmake requires LOCALE_DIR and OUTPUT_FILE")
endif()

file(GLOB locale_files "${LOCALE_DIR}/*.json")
if(NOT locale_files)
    message(FATAL_ERROR "No locale JSON files found in ${LOCALE_DIR}")
endif()
list(SORT locale_files)

get_filename_component(output_dir "${OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${output_dir}")

# Emit every byte as a \xNN escape so the generated translation unit is
# ASCII-only. This avoids MSVC source-codepage issues (C4828) and keeps the
# embedded UTF-8 JSON bytes byte-for-byte identical on every compiler.
set(locale_chunk_bytes 128)

file(WRITE "${OUTPUT_FILE}"
    "#include <aw/spoofiq/core/detail/embedded_locales.hpp>\n\n"
    "namespace aw::spoofiq::core::detail {\n\n"
    "const std::vector<EmbeddedLocale>& embedded_locales() {\n"
    "    static const std::vector<EmbeddedLocale> locales = {\n")

foreach(locale_file IN LISTS locale_files)
    get_filename_component(locale_code "${locale_file}" NAME_WE)
    file(READ "${locale_file}" locale_json)
    string(LENGTH "${locale_json}" json_length)

    file(APPEND "${OUTPUT_FILE}" "        {\"${locale_code}\",\n")
    if(json_length EQUAL 0)
        file(APPEND "${OUTPUT_FILE}" "            \"\"\n")
    else()
        set(offset 0)
        while(offset LESS json_length)
            math(EXPR remaining "${json_length} - ${offset}")
            if(remaining GREATER locale_chunk_bytes)
                set(chunk_length ${locale_chunk_bytes})
            else()
                set(chunk_length ${remaining})
            endif()
            string(SUBSTRING "${locale_json}" ${offset} ${chunk_length} json_chunk)
            string(HEX "${json_chunk}" chunk_hex)
            string(REGEX REPLACE "([0-9a-f][0-9a-f])" "\\\\x\\1" chunk_escaped "${chunk_hex}")
            file(APPEND "${OUTPUT_FILE}" "            \"${chunk_escaped}\"\n")
            math(EXPR offset "${offset} + ${chunk_length}")
        endwhile()
    endif()
    file(APPEND "${OUTPUT_FILE}" "        },\n")
endforeach()

file(APPEND "${OUTPUT_FILE}"
    "    };\n"
    "    return locales;\n"
    "}\n\n"
    "} // namespace aw::spoofiq::core::detail\n")
