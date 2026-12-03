# The measurement program behind the README's "Measurements" table.
# Built with everything else so it keeps compiling, but not run as a test:
# it plays 110,000 games and is meant to be run by hand, in Release.
add_executable(seabattle_measure measure.cpp)
target_link_libraries(seabattle_measure PRIVATE seabattle)
