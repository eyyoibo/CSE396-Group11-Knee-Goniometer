# ESP-IDF component registration for the goniometer firmware.
# PlatformIO's espidf framework needs this file to know which sources
# and include directories belong to the "main" component.
idf_component_register(
    SRCS "main.c" "packet_core.c"
    INCLUDE_DIRS "." "../include"
)
