# Stage 0 probes: small programs that prove or time one thing on a real PC.
# They are not part of the app.
function(snip_add_probe name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE snip_options ${ARGN})
endfunction()

# Safe on a desktop in use: shows nothing, presses nothing, keeps no picture.
snip_add_probe(CaptureTiming d3d11 dxgi gdi32 user32)

# Shows a small square in the lower right for a few seconds. Takes no focus or input.
snip_add_probe(ExcludeFromCapture d3d11 dcomp dwmapi dxgi gdi32 user32)
