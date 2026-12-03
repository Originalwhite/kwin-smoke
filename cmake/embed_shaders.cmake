# Inlines common.glsl into each smoke shader and writes them as C++ raw strings.
# The "#version 300 es" line is kept; the effect swaps it for desktop GL at runtime.
set(names VERTEX:smoke.vert VELOCITY:velocity.frag DIVERGENCE:divergence.frag
    PRESSURE:pressure.frag PROJECT:project.frag ADVECT:advect.frag DYE:dye.frag
    COMPOSITE:smoke.frag)
file(READ "${SOURCE_DIR}/common.glsl" common)
set(out "#pragma once\n#include <string_view>\nnamespace smoke_shader {\n")
foreach(entry IN LISTS names)
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 id)
    list(GET parts 1 file)
    file(READ "${SOURCE_DIR}/${file}" text)
    string(REPLACE "#include \"common.glsl\"" "${common}" text "${text}")
    string(APPEND out "inline constexpr std::string_view ${id} = R\"GLSL(${text})GLSL\";\n")
endforeach()
string(APPEND out "}\n")
file(WRITE "${OUTPUT}" "${out}")
