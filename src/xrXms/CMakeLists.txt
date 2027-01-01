add_library(xrXms OBJECT)

target_sources_grouped(
    TARGET xrXms
    NAME "Kernel"
    FILES
    Layers.cpp
    Layers.h
    stdafx.h
)

target_sources_grouped(
    TARGET xrXms
    NAME "Modules"
    FILES
    xms_actions.cpp
    xms_actions.h
    xms_assets.cpp
    xms_assets.h
    xms_catalog.cpp
    xms_catalog.h
    xms_characters.cpp
    xms_characters.h
    xms_classes.cpp
    xms_classes.h
    xms_core.cpp
    xms_core.h
    xms_cut_clip.cpp
    xms_cut_clip.h
    xms_interface.cpp
    xms_interface.h
    xms_items.cpp
    xms_items.h
    xms_level_edits.cpp
    xms_level_edits.h
    xms_level_things.cpp
    xms_level_things.h
    xms_ltx.cpp
    xms_ltx.h
    xms_ltxp.cpp
    xms_ltxp.h
    xms_luadata.cpp
    xms_luadata.h
    xms_names.h
    xms_netmark.cpp
    xms_netmark.h
    xms_netrule.h
    xms_play_order.cpp
    xms_play_order.h
    xms_tables.cpp
    xms_tables.h
    xms_xml.cpp
    xms_xml.h
)

target_include_directories(xrXms
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrXms
    PRIVATE
    xrCore
    xrNet
)

target_precompile_headers(xrXms
    PRIVATE
    stdafx.h
)
