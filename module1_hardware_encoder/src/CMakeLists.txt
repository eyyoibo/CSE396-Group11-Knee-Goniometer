# ESP-IDF component registration for the goniometer firmware.
# PlatformIO's espidf framework needs this file to know which sources
# and include directories belong to the "main" component. packet_core.c is
# shared with the host programs and lives in core/ (the only copy).
idf_component_register(
    SRCS "main.c" "../../core/src/packet_core.c"
    INCLUDE_DIRS "." "../include" "../../core/include"
)
