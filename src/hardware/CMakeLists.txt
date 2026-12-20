add_library(caelestia-hardware STATIC
    hardwarenode.cpp
    hardwareimpl.cpp
)
add_include(caelestia-hardware)
target_link_libraries(caelestia-hardware PUBLIC caelestia-parser caelestia-common caelestia::caelestia)
