# One file that installs the app for the person who opens it, made with nothing but Windows itself.
add_executable(MakeSetup MakeSetup.cpp)
target_link_libraries(MakeSetup PRIVATE snip_core msi ole32)

set(SNIP_SETUP "${CMAKE_BINARY_DIR}/$<CONFIG>/${SNIP_APP_NAME} Setup.msi")
add_custom_command(
  OUTPUT ${SNIP_SETUP}
  COMMAND MakeSetup $<TARGET_FILE:Snipping> ${PROJECT_SOURCE_DIR}/src/app/App.ico ${SNIP_SETUP} ${PROJECT_VERSION}
  DEPENDS MakeSetup Snipping ${PROJECT_SOURCE_DIR}/src/app/App.ico
  VERBATIM)
add_custom_target(Setup ALL DEPENDS ${SNIP_SETUP})
