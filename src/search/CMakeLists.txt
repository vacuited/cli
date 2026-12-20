add_library(caelestia-search STATIC
    searchnode.cpp
    searchimpl.cpp
)
add_include(caelestia-search)
target_link_libraries(caelestia-search PUBLIC caelestia-parser caelestia-common caelestia::caelestia Qt::Gui)
