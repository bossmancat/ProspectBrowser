embed_files(${CMAKE_BINARY_DIR}/setup_files.rc "PROGRAM=${CMAKE_BINARY_DIR}/ProspectBrowser.exe")
set_source_files_properties(${CMAKE_BINARY_DIR}/setup_files.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_BINARY_DIR}/ProspectBrowser.exe)
# The resource compiler does not report what a script includes.
set_source_files_properties(${CMAKE_SOURCE_DIR}/resources/setup.rc PROPERTIES
  OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/resources/prospect.ico;${CMAKE_SOURCE_DIR}/resources/app.manifest")
add_executable(ProspectBrowserSetup WIN32 setup.cpp install.cpp ${CMAKE_SOURCE_DIR}/resources/setup.rc ${CMAKE_BINARY_DIR}/setup_files.rc)
add_dependencies(ProspectBrowserSetup ProspectBrowser)
target_link_libraries(ProspectBrowserSetup PRIVATE core webview2_sdk
  dwmapi comctl32 propsys ole32 shell32 user32 gdi32 advapi32 version)
target_link_options(ProspectBrowserSetup PRIVATE /MANIFEST:NO)
set_target_properties(ProspectBrowserSetup PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
