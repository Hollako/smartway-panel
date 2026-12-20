# GNU ar s writes the archive symbol index. Use the same archiver for both steps.
if(CMAKE_HOST_WIN32 AND IDF_TARGET STREQUAL "esp32s3")
    foreach(lang C CXX ASM)
        set(CMAKE_${lang}_ARCHIVE_FINISH "<CMAKE_AR> s <TARGET>")
    endforeach()
    if(COMMAND idf_build_set_property AND NOT BOOTLOADER_BUILD)
        idf_build_set_property(EXTRA_CMAKE_ARGS "-DCMAKE_PROJECT_INCLUDE=${CMAKE_CURRENT_LIST_FILE}" APPEND)
    endif()
endif()
