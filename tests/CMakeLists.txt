# Advanced Limiter - offline DSP / processor tests (JUCE UnitTest based)
#
# Links against the plugin's shared-code static library so the tests exercise
# exactly the code that ships. Build with -DADVANCED_LIMITER_BUILD_TESTS=ON,
# run with `ctest --test-dir build` or `build/tests/AdvancedLimiterTests`.

add_executable(AdvancedLimiterTests
    TestMain.cpp
    TestHelpers.h
    TruePeakTests.cpp
    LatencyTests.cpp
    LoudnessTests.cpp
    DitherTests.cpp
    ProcessorTests.cpp
    ConformanceTests.cpp
    FeatureTests.cpp
    SurroundTests.cpp
    Benchmark.cpp
    Screenshots.cpp
    StyleReport.cpp
)

target_compile_features(AdvancedLimiterTests PRIVATE cxx_std_20)

# Reuse the shared-code target's include paths and JUCE/plugin definitions
target_include_directories(AdvancedLimiterTests PRIVATE
    $<TARGET_PROPERTY:AdvancedLimiter,INCLUDE_DIRECTORIES>)
target_compile_definitions(AdvancedLimiterTests PRIVATE
    $<TARGET_PROPERTY:AdvancedLimiter,COMPILE_DEFINITIONS>)

target_link_libraries(AdvancedLimiterTests PRIVATE AdvancedLimiter pfs_test)

add_test(NAME AdvancedLimiterTests COMMAND AdvancedLimiterTests)

# Documentation screenshot host: opens the real editor in a window and runs the
# processor on a synthetic loop. Not a test; used by tools/capture_screenshots.sh.
add_executable(AdvancedLimiterDocShotHost DocShotHost.cpp)
target_include_directories(AdvancedLimiterDocShotHost PRIVATE
    $<TARGET_PROPERTY:AdvancedLimiter,INCLUDE_DIRECTORIES>)
target_compile_definitions(AdvancedLimiterDocShotHost PRIVATE
    $<TARGET_PROPERTY:AdvancedLimiter,COMPILE_DEFINITIONS>)
target_link_libraries(AdvancedLimiterDocShotHost PRIVATE AdvancedLimiter)
