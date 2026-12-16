# Cross-platform application benchmark / quality report generator.
add_executable(panobeauty_bench bench_main.cpp metrics.cpp)
target_link_libraries(panobeauty_bench PRIVATE panobeauty_studio_core)
panobeauty_apply_warnings(panobeauty_bench)