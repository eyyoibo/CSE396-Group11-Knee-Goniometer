# ESP-IDF component registration for the goniometer firmware.
# PlatformIO's espidf framework needs this file to know which sources
# and include directories belong to the "main" component. packet_core.c is
# shared with the host programs and lives in core/ (the only copy); so are the
# board_log files, which store and send the recordings. board_log_client.c is
# the host's side and not needed here.
idf_component_register(
    SRCS "main.c" "recorder.c" "../../core/src/packet_core.c"
         "../../core/src/board_log.c" "../../core/src/board_log_format.c"
         "../../core/src/board_log_frame.c" "../../core/src/board_log_service.c"
    INCLUDE_DIRS "." "../include" "../../core/include"
)
