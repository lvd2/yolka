# The esp_driver_* split components exist since ESP-IDF v5.3. Older 5.x has them in "driver".
if("${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}" VERSION_GREATER_EQUAL "5.3")
    set(drivers esp_driver_dac esp_driver_uart esp_driver_gpio)
else()
    set(drivers driver)
endif()

idf_component_register(SRCS "main.c"
                            "audio_task.c"
                            "uart_task.c"
                            "ay_cmd.c"
                            "ay_engine.c"
                            "ay_synth.c"
                            "ay_shared.c"
                            "io_ports.c"
                       INCLUDE_DIRS "."
                       REQUIRES ayumi ay_proto ${drivers} esp_timer)

# The render loop is the hot path: build this component with -O2 whatever
# the project optimisation level is.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
