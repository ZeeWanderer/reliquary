# Qt's BIG_RESOURCES uses one output path for every configuration. Keep the
# object per configuration so switching between Release and Debug never
# replaces the other build's embedded images or forces another link.
function(reliquary_artwork target name qrc)
    set(stub "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/${name}.cpp")
    set(object "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/${name}.o")
    add_custom_command(OUTPUT "${stub}"
        COMMAND Qt6::rcc --name "${name}" --pass 1 --depfile "${stub}.d"
                --output "${stub}" "${qrc}"
        DEPENDS Qt6::rcc "${qrc}" ${ARGN}
        DEPFILE "${stub}.d" VERBATIM)
    add_library(${name}_stub OBJECT "${stub}")
    # rcc's second pass patches a native object in place of LLVM bitcode.
    set_target_properties(${name}_stub PROPERTIES AUTOMOC OFF AUTOUIC OFF
        INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)

    # Compile only the registration stub. rcc fills in its reserved data
    # directly, without passing megabytes of C++ byte literals to Clang.
    add_custom_command(OUTPUT "${object}"
        COMMAND Qt6::rcc --name "${name}" --pass 2 --temp "$<TARGET_OBJECTS:${name}_stub>"
                --output "${object}" "${qrc}"
        DEPENDS Qt6::rcc ${name}_stub "$<TARGET_OBJECTS:${name}_stub>" "${stub}" VERBATIM)
    add_custom_target(${name}_resources DEPENDS "${object}")
    add_dependencies(${target} ${name}_resources)
    target_sources(${target} INTERFACE "${object}")
endfunction()
