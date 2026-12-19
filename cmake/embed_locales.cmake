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

file(WRITE "${OUTPUT_FILE}"
    "#include <aw/spoofiq/core/detail/embedded_locales.hpp>\n\n"
    "namespace aw::spoofiq::core::detail {\n\n"
    "const std::vector<EmbeddedLocale>& embedded_locales() {\n"
    "    static const std::vector<EmbeddedLocale> locales = {\n")

foreach(locale_file IN LISTS locale_files)
    get_filename_component(locale_code "${locale_file}" NAME_WE)
    file(READ "${locale_file}" locale_json)
    file(APPEND "${OUTPUT_FILE}"
        "        {\"${locale_code}\", R\"SPOOFIQ_LOCALE(\n${locale_json})SPOOFIQ_LOCALE\"},\n")
endforeach()

file(APPEND "${OUTPUT_FILE}"
    "    };\n"
    "    return locales;\n"
    "}\n\n"
    "} // namespace aw::spoofiq::core::detail\n")
