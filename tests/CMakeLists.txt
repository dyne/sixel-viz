set(cli_version_args "-Dversion=${SI_BUILD_VERSION}" "-Dmusl_sdk=${SI_MUSL_SDK_VERSION}")

add_executable(sdk_smoke sdk_smoke.cpp)
target_link_libraries(sdk_smoke PRIVATE FFmpeg::FFmpeg LibSixel::LibSixel)
add_test(NAME sdk.smoke COMMAND sdk_smoke)
set_tests_properties(sdk.smoke PROPERTIES LABELS cli)

add_executable(sdk_decode sdk_decode.cpp)
target_link_libraries(sdk_decode PRIVATE FFmpeg::FFmpeg)
foreach(format IN ITEMS svg gif)
  add_test(NAME sdk.decode.${format}
    COMMAND sdk_decode ${format} "two-colors.${format}")
  set_tests_properties(sdk.decode.${format} PROPERTIES
    LABELS media
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
endforeach()

add_executable(media_decode media_decode.cpp)
target_link_libraries(media_decode PRIVATE si_media)

set(fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set(literal "${CMAKE_CURRENT_BINARY_DIR}/literal")
file(MAKE_DIRECTORY "${literal}")
foreach(name IN ITEMS renamed.bin frame%03d.png frame001.png frame002.png missing001.png)
  configure_file("${fixtures}/alpha.png" "${literal}/${name}" COPYONLY)
endforeach()

function(add_media_case name kind input)
  add_test(NAME media.${name} COMMAND media_decode "${kind}" "${input}")
  set_tests_properties(media.${name} PROPERTIES LABELS media)
endfunction()

add_media_case(png png "${fixtures}/alpha.png")
add_media_case(renamed png "${literal}/renamed.bin")
add_media_case(literal_percent png "${literal}/frame%03d.png")
add_media_case(jpeg jpeg "${fixtures}/oriented.jpg")
add_media_case(mirrored_jpeg mirrored "${fixtures}/mirrored.jpg")
add_media_case(svg_alpha svg_alpha "${fixtures}/alpha-edge.svg")
add_media_case(limited_yuv limited_yuv "${fixtures}/limited-yuv.mkv")
add_media_case(covered_video covered "${fixtures}/covered.mp4")
foreach(format IN ITEMS bmp tiff webp gif svg)
  add_media_case("${format}" "${format}" "${fixtures}/two-colors.${format}")
endforeach()
foreach(format IN ITEMS ppm qoi jxl)
  add_media_case("optional_${format}" "${format}" "${fixtures}/two-colors.${format}")
  set_tests_properties(media.optional_${format} PROPERTIES
    LABELS "media;media-optional" SKIP_RETURN_CODE 77)
endforeach()

add_executable(diagnostic_test diagnostic_test.cpp)
target_link_libraries(diagnostic_test PRIVATE si_gallery)
add_test(NAME cli.exception_diagnostic
  COMMAND "${CMAKE_COMMAND}" "-Dprogram=$<TARGET_FILE:diagnostic_test>"
    "-Dinput=${fixtures}/oriented.jpg" "-Ddiagnostic=write failed[?]detail[?]here"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/media_error.cmake")
set_tests_properties(cli.exception_diagnostic PROPERTIES LABELS cli)

function(add_media_error name input diagnostic)
  add_test(NAME media.${name}
    COMMAND "${CMAKE_COMMAND}" "-Dprogram=$<TARGET_FILE:si>"
      "-Dinput=${input}" "-Ddiagnostic=${diagnostic}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/media_error.cmake")
  set_tests_properties(media.${name} PROPERTIES LABELS media)
endfunction()
add_media_error(corrupt_input "${fixtures}/corrupt.bin" "si: .*unsupported media type text/plain")
configure_file("${fixtures}/corrupt.bin" "${literal}/not-a-photo.jpg" COPYONLY)
add_media_error(misleading_extension "${literal}/not-a-photo.jpg" "si: .*unsupported media type text/plain")
add_media_error(audio_only "${fixtures}/audio-only.wav" "si: .*unsupported media type audio/")
# The valid SVG declares a canvas just beyond the frame limit.
file(WRITE "${literal}/large.svg" "<svg xmlns='http://www.w3.org/2000/svg' width='8001' height='8000'><rect width='8' height='4'/></svg>")
add_media_error(pixel_limit "${literal}/large.svg" "si: .*(media packet|media frame|megapixel limit|media decoder|read media streams)")
add_media_error(secondary_input "${fixtures}/secondary-input.ffconcat" "si: .*unsupported media type")
add_media_error(missing_pattern "${literal}/missing%03d.png" "si: cannot open")

add_executable(sixel_test sixel_test.cpp)
target_link_libraries(sixel_test PRIVATE si_sixel si_fit si_terminal)
foreach(case IN ITEMS padded short_write midframe_failure flush_failure bad_buffer multiple_bands)
  add_test(NAME sixel.${case} COMMAND sixel_test ${case})
  set_tests_properties(sixel.${case} PROPERTIES LABELS sixel)
endforeach()

add_test(NAME sixel.round_trip COMMAND "${CMAKE_COMMAND}"
  ${cli_version_args}
  "-Dcase_name=still" "-Dprogram=$<TARGET_FILE:si>" "-Dverify=$<TARGET_FILE:sixel_test>"
  "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/sixel-round-trip"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
set_tests_properties(sixel.round_trip PROPERTIES LABELS sixel)

if(UNIX)
  add_test(NAME sixel.closed_pipe
    COMMAND sixel_test closed_pipe "$<TARGET_FILE:si>" "${fixtures}/two-colors.gif")
  set_tests_properties(sixel.closed_pipe PROPERTIES LABELS sixel TIMEOUT 10)
endif()

add_executable(geometry_test geometry_test.cpp)
target_link_libraries(geometry_test PRIVATE si_terminal)
foreach(case IN ITEMS pixel_metrics measured_cells cell_only zero_size one_row cell_size pipe)
  add_test(NAME geometry.${case} COMMAND geometry_test ${case})
  set_tests_properties(geometry.${case} PROPERTIES LABELS geometry TIMEOUT 10)
endforeach()

add_test(NAME geometry.invalid_cell_override COMMAND "${CMAKE_COMMAND}"
  ${cli_version_args}
  "-Dcase_name=invalid_cell_override" "-Dprogram=$<TARGET_FILE:si>"
  "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/invalid-cell-override"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
set_tests_properties(geometry.invalid_cell_override PROPERTIES LABELS geometry TIMEOUT 10)

add_executable(fit_test fit_test.cpp)
target_link_libraries(fit_test PRIVATE si_fit si_media)
foreach(case IN ITEMS dimensions rounding pixels range)
  add_test(NAME geometry.fit_${case} COMMAND fit_test ${case})
  set_tests_properties(geometry.fit_${case} PROPERTIES LABELS geometry TIMEOUT 10)
endforeach()
add_test(NAME geometry.fit_rotated COMMAND fit_test rotated "${fixtures}/oriented.jpg")
add_test(NAME geometry.fit_bounded_video COMMAND fit_test bounded_video "${fixtures}/covered.mp4")
add_test(NAME geometry.fit_terminal COMMAND sixel_test fit_terminal)
add_test(NAME geometry.fit_redirected COMMAND "${CMAKE_COMMAND}"
  ${cli_version_args}
  "-Dcase_name=anamorphic" "-Dprogram=$<TARGET_FILE:si>" "-Dverify=$<TARGET_FILE:sixel_test>"
  "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/fit-redirected" -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
set_tests_properties(geometry.fit_rotated geometry.fit_bounded_video geometry.fit_terminal geometry.fit_redirected
  PROPERTIES LABELS geometry TIMEOUT 10)

add_executable(playback_test playback_test.cpp)
target_link_libraries(playback_test PRIVATE si_playback si_terminal si_sixel si_fit)

function(add_playback_case name fixture)
  add_test(NAME playback.${name} COMMAND playback_test ${name} "${fixtures}/${fixture}")
  set_tests_properties(playback.${name} PROPERTIES LABELS playback TIMEOUT 10)
endfunction()

add_playback_case(variable_rate variable-rate.mkv)
add_playback_case(reordered limited-yuv.mkv)
add_playback_case(missing_timestamps untimed.h264)
add_playback_case(gif once-disposal.gif)
add_playback_case(slow limited-yuv.mkv)
add_playback_case(redirected limited-yuv.mkv)
add_playback_case(resize once-disposal.gif)
add_playback_case(seek_bounds seek-timeline.mkv)
add_test(NAME playback.invalid_timestamps COMMAND playback_test invalid_timestamps)
add_test(NAME playback.seek_keys COMMAND playback_test seek_keys)
add_test(NAME playback.overloaded_video COMMAND playback_test overloaded_video)
add_test(NAME playback.cancel_before_pending COMMAND playback_test cancel_before_pending)
add_test(NAME playback.redirected_bytes COMMAND "${CMAKE_COMMAND}"
  ${cli_version_args}
  "-Dcase_name=playback_gif" "-Dprogram=$<TARGET_FILE:si>" "-Dverify=$<TARGET_FILE:playback_test>"
  "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/playback-redirected" -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
set_tests_properties(playback.invalid_timestamps playback.seek_keys playback.overloaded_video
  playback.cancel_before_pending playback.redirected_bytes
  PROPERTIES LABELS playback TIMEOUT 10)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR APPLE)
  add_executable(terminal_playback_pty terminal_playback_pty.cpp)
  find_library(PTY_UTIL_LIBRARY util)
  if(PTY_UTIL_LIBRARY)
    target_link_libraries(terminal_playback_pty PRIVATE "${PTY_UTIL_LIBRARY}")
  endif()
  function(add_pty_case name fixture)
    add_test(NAME playback.pty_${name}
      COMMAND terminal_playback_pty ${name} "$<TARGET_FILE:si>" "${fixtures}/${fixture}")
    set_tests_properties(playback.pty_${name} PROPERTIES LABELS playback TIMEOUT 12)
  endfunction()
  add_pty_case(resize resize-motion.gif)
  add_pty_case(interrupt_hold once-disposal.gif)
  add_pty_case(interrupt_write resize-motion.gif)
  add_pty_case(quit_write resize-motion.gif)
  add_pty_case(quit_q variable-rate.mkv)
  add_pty_case(quit_escape variable-rate.mkv)
  foreach(case IN ITEMS probe_force probe_silent probe_malformed probe_vt100 probe_no_sixel)
    add_test(NAME cli.${case} COMMAND terminal_playback_pty ${case} "$<TARGET_FILE:si>" "${fixtures}/oriented.jpg")
    set_tests_properties(cli.${case} PROPERTIES LABELS cli TIMEOUT 8)
  endforeach()
  set(gallery_work "${CMAKE_CURRENT_BINARY_DIR}/gallery-pty")
  file(MAKE_DIRECTORY "${gallery_work}/catalog")
  configure_file("${fixtures}/alpha.png" "${gallery_work}/catalog/left.png" COPYONLY)
  configure_file("${fixtures}/circle-portrait.svg" "${gallery_work}/catalog/right.svg" COPYONLY)
  configure_file("${fixtures}/two-colors.gif" "${gallery_work}/catalog/third.gif" COPYONLY)
  configure_file("${fixtures}/seek-timeline.mkv" "${gallery_work}/catalog-video/clip.mkv" COPYONLY)
  foreach(case IN ITEMS gallery gallery_narrow gallery_wide gallery_estimated single_estimated single_narrow
                        gallery_video_caption gallery_video_caption_estimated)
    if(case MATCHES "^single_")
      set(input catalog/left.png)
    elseif(case MATCHES "^gallery_video_caption")
      set(input catalog-video)
    else()
      set(input catalog)
    endif()
    add_test(NAME cli.${case}_pty COMMAND terminal_playback_pty ${case} "$<TARGET_FILE:si>" "${input}")
    set_tests_properties(cli.${case}_pty PROPERTIES LABELS cli TIMEOUT 10 WORKING_DIRECTORY "${gallery_work}")
  endforeach()

  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    foreach(case IN ITEMS navigation thumbnail_size still_preview video_preview video_seek
                          video_seek_under_load standalone_seek escape q_empty interrupt no_terminal)
      add_test(NAME gallery.interactive_${case}
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/gallery_browser_pty.py"
          ${case} "$<TARGET_FILE:si>" "${fixtures}/two-colors.gif" "${CMAKE_CURRENT_BINARY_DIR}")
      set_tests_properties(gallery.interactive_${case} PROPERTIES LABELS cli TIMEOUT 15)
    endforeach()
  endif()
endif()

add_test(NAME sdk.missing
  COMMAND "${CMAKE_COMMAND}"
    "-Dsource=${PROJECT_SOURCE_DIR}"
    "-Dbuild=${CMAKE_CURRENT_BINARY_DIR}/missing-sdk"
    "-Dgenerator=${CMAKE_GENERATOR}"
    "-Dplatform=${CMAKE_GENERATOR_PLATFORM}"
    "-Dtoolset=${CMAKE_GENERATOR_TOOLSET}"
    "-Dtoolchain=${CMAKE_TOOLCHAIN_FILE}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/missing_sdk.cmake")
set_tests_properties(sdk.missing PROPERTIES LABELS cli)

foreach(case IN ITEMS help version no_operand unknown_extra_option unknown_option missing_file
                      directory spaces unicode end_options diagnostic_text)
  add_test(NAME cli.${case}
    COMMAND "${CMAKE_COMMAND}"
      ${cli_version_args}
      "-Dcase_name=${case}" "-Dprogram=$<TARGET_FILE:si>"
      "-Dverify=$<TARGET_FILE:sixel_test>"
      "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/cli-tests/${case}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
  set_tests_properties(cli.${case} PROPERTIES LABELS cli)
endforeach()

foreach(case IN ITEMS help version)
  add_test(NAME install.${case}
    COMMAND "${CMAKE_COMMAND}"
      ${cli_version_args}
      "-Dcase_name=${case}" "-Dbuild=${PROJECT_BINARY_DIR}" "-Dconfig=$<CONFIG>"
      "-Dwork=${CMAKE_CURRENT_BINARY_DIR}/install-test/${case}"
      "-Dbindir=${CMAKE_INSTALL_BINDIR}" "-Dexe_suffix=${CMAKE_EXECUTABLE_SUFFIX}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_test.cmake")
  set_tests_properties(install.${case} PROPERTIES LABELS install)
endforeach()
