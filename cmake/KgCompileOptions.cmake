# Compiler options for the project's own code. Third-party targets must not
# link kg_compile_options, and their headers are included as SYSTEM.
option(KG_SANITIZE "Build with the address and undefined-behaviour sanitizers" OFF)

add_library(kg_compile_options INTERFACE)
# Results must not depend on the CPU: no fused multiply-add contraction.
target_compile_options(kg_compile_options INTERFACE
    -Wall -Wextra -Werror -ffp-contract=off)

if(KG_SANITIZE)
    target_compile_options(kg_compile_options INTERFACE
        -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(kg_compile_options INTERFACE -fsanitize=address,undefined)
endif()
