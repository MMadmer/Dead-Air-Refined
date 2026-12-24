# What ctest runs: the suites of GrizzlyTests, found when ctest starts. tools/check.py builds the program, says where the game
# is and runs them with every other check of the repository; by hand:
#   cmake --build --preset windows-x64-dev --target GrizzlyTests
#   ctest --preset windows-x64-dev [-L golden] [-R "^xms$"]
# The labels: unit; golden (compared with src/tests/golden); gamedata (reads the game GRIZZLY_TESTS_GAME of the environment names,
# skipped without one); bench (times: a preset of their own).

# (Empty: every suite there is.)
get_property(_suites GLOBAL PROPERTY GRIZZLY_TESTS_SUITES)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/tests/suites-$<CONFIG>.cmake" CONTENT "set(GRIZZLY_TESTS \"$<TARGET_FILE:GrizzlyTests>\")
set(GRIZZLY_TESTS_FOLDER \"${CMAKE_SOURCE_DIR}/src/tests\")
set(GRIZZLY_TESTS_SUITES \"${_suites}\")
include(\"${CMAKE_SOURCE_DIR}/src/tests/suites.cmake\")
")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/tests/suites.cmake" @ONLY CONTENT [[
include("@CMAKE_BINARY_DIR@/tests/suites-${CTEST_CONFIGURATION_TYPE}.cmake")
]])
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${CMAKE_BINARY_DIR}/tests/suites.cmake")
