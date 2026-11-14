# racso_render: offline renderer for patches (factory or .racso files) through the real processor.
#   racso_render --patch <file.racso|factory:Name> --notes "60,64,67" --dur 4 --sr 48000 --out out.wav
#   racso_render --all-factory <dir> [--notes ...] [--dur ...] [--sr ...]
add_executable(racso_render main.cpp)
target_link_libraries(racso_render PRIVATE racso_plugin_core)
racso_apply_flags(racso_render)
