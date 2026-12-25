idf_component_register(
    SRCS "main.c" "echo_wrap.c"
    INCLUDE_DIRS "."
    REQUIRES echo_codec esp_psram esp_timer esp_system heap
)

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_LIST_DIR}/../../../tests/data/telemetry.txt" BINARY)
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_LIST_DIR}/../../../tests/data/tele2.txt" BINARY)
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_LIST_DIR}/../../../tests/data/json.txt" BINARY)

    target_link_libraries(${COMPONENT_LIB} INTERFACE
        "-Wl,--wrap=malloc"
        "-Wl,--wrap=calloc"
        "-Wl,--wrap=realloc"
        "-Wl,--wrap=free"
    )
endif()
