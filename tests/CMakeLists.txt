# One executable per subject. A test fails by returning a non-zero exit code.
function(snip_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE snip_core ${ARGN})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

snip_add_test(ImageTests)

# Reads GIFs without sharing any code with the recorder, so it can judge what that writes.
add_library(gif_reader STATIC GifReader.cpp)
target_link_libraries(gif_reader PUBLIC snip_core)
snip_add_test(GifReaderTests gif_reader)

snip_add_test(LzwPackerTests gif_reader snip_recorder)
snip_add_test(GifEncoderTests gif_reader snip_recorder)
