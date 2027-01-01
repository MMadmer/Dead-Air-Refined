add_library(xrLife OBJECT)

target_sources_grouped(
    TARGET xrLife
    NAME "Kernel"
    FILES
    "stdafx.h"
)

target_sources_grouped(
    TARGET xrLife
    NAME "Edges"
    FILES
    "Facts.h"
    "Intents.h"
    "Reading.cpp"
    "Reading.h"
    "Record.cpp"
    "Record.h"
    "Team.h"
    "World.cpp"
    "World.h"
)

target_sources_grouped(
    TARGET xrLife
    NAME "Tables"
    FILES
    "Amounts.h"
    "Ids.h"
    "Map.cpp"
    "Map.h"
    "Measures.h"
    "Names.h"
    "Numbers.cpp"
    "Numbers.h"
    "Rules.cpp"
    "Rules.h"
    "State.cpp"
    "State.h"
)

target_sources_grouped(
    TARGET xrLife
    NAME "Systems"
    FILES
    "Air.cpp"
    "Beasts.cpp"
    "Check.cpp"
    "Choice.cpp"
    "Companies.cpp"
    "Day.cpp"
    "Factions.cpp"
    "Fights.cpp"
    "Frame.cpp"
    "Goods.cpp"
    "Hazards.cpp"
    "Journal.cpp"
    "Meetings.cpp"
    "People.cpp"
    "Places.cpp"
    "Roads.cpp"
    "Systems.h"
    "Zone.cpp"
)

target_include_directories(xrLife
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrLife
    PRIVATE
    xrCore
)

target_precompile_headers(xrLife
    PRIVATE
    stdafx.h
)
