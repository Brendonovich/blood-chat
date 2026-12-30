set(BLOOD_FRAMEWORKS "")
foreach(f AppKit Metal QuartzCore CoreText CoreGraphics ImageIO UniformTypeIdentifiers Carbon CoreVideo IOSurface Foundation CoreFoundation)
  list(APPEND BLOOD_FRAMEWORKS "-framework ${f}")
endforeach()

function(blood_obs_plugin name id title generated)
  cmake_parse_arguments(DOCK "" "RESOURCES" "" ${ARGN})
  if(DOCK_UNPARSED_ARGUMENTS OR DOCK_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "Invalid blood_obs_plugin arguments: ${ARGN}")
  endif()
  set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  if(WIN32)
    if(DEFINED QT_SDK)
      list(APPEND CMAKE_PREFIX_PATH "${QT_SDK}")
    endif()
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    add_library(${name} MODULE "${src}/plugin.cpp" "${src}/dll_loader_win.cpp")
    target_compile_features(${name} PRIVATE cxx_std_17)
    target_compile_definitions(${name} PRIVATE DOCK_ID="${id}" DOCK_TITLE="${title}")
    if(MSVC)
      target_compile_options(${name} PRIVATE /utf-8)
    endif()
    target_include_directories(${name} PRIVATE "${generated}")
    target_link_libraries(${name} PRIVATE Qt6::Widgets)
    target_sources(${name} PRIVATE "${src}/exports.def")
    set_target_properties(${name} PROPERTIES PREFIX "" SUFFIX ".dll" OUTPUT_NAME "blood-chat"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/blood-chat/bin/64bit"
      RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/blood-chat/bin/64bit"
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/package/blood-chat/bin/64bit"
      LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/package/blood-chat/bin/64bit")
    if(DOCK_RESOURCES)
      get_filename_component(resources "${DOCK_RESOURCES}" ABSOLUTE)
      if(NOT IS_DIRECTORY "${resources}")
        message(FATAL_ERROR "Expected a resources directory: ${resources}")
      endif()
      target_compile_definitions(${name} PRIVATE DOCK_HAS_RESOURCES)
      set(dest "${CMAKE_BINARY_DIR}/package/blood-chat/data")
      add_custom_target(${name}_resources ALL
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${dest}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${dest}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${resources}" "${dest}"
        DEPENDS ${name} VERBATIM)
    endif()
    return()
  endif()
  set(host "${OBS_APP}/Contents/Frameworks")
  set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  add_library(${name} MODULE "${src}/plugin.cpp")
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_compile_definitions(${name} PRIVATE DOCK_ID="${id}" DOCK_TITLE="${title}")
  target_include_directories(${name} PRIVATE "${generated}")
  target_compile_options(${name} PRIVATE "-F${QT_SDK}/lib")
  target_link_options(${name} PRIVATE "-F${host}" "-Wl,-exported_symbols_list,${src}/exports.txt")
  target_link_libraries(${name} PRIVATE "${generated}/libdock.a" "${host}/obs-frontend-api.dylib")
  target_link_libraries(${name} PRIVATE "-framework QtWidgets" "-framework QtGui" "-framework QtCore" "-framework libobs" ${BLOOD_FRAMEWORKS})
  set_target_properties(${name} PROPERTIES PREFIX "" SUFFIX "" BUNDLE TRUE BUNDLE_EXTENSION plugin
    BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "@executable_path/../Frameworks"
    MACOSX_BUNDLE_INFO_PLIST "${src}/Info.plist.in")
  set_target_properties(${name} PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "${id}")
  if(DOCK_RESOURCES)
    get_filename_component(resources "${DOCK_RESOURCES}" ABSOLUTE)
    if(NOT IS_DIRECTORY "${resources}")
      message(FATAL_ERROR "Expected a resources directory: ${resources}")
    endif()
    target_compile_definitions(${name} PRIVATE DOCK_HAS_RESOURCES)
    # Refresh even on an incremental build with only font/asset changes.
    set(dest "$<TARGET_BUNDLE_CONTENT_DIR:${name}>/Resources")
    add_custom_target(${name}_resources ALL
      COMMAND "${CMAKE_COMMAND}" -E rm -rf "${dest}"
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${resources}" "${dest}"
      DEPENDS ${name} VERBATIM)
  endif()
endfunction()
