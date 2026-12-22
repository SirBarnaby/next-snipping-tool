# One executable per subject. A test fails by returning a non-zero exit code.
function(snip_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE snip_core)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

snip_add_test(ImageTests)
snip_add_test(RectTests)
