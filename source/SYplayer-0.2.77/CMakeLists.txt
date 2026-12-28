cmake_minimum_required(VERSION 3.24)
project(SYplayer VERSION 0.2.91 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Concurrent)

add_executable(SYplayer WIN32
    src/main.cpp
    src/mpvengine.cpp
    src/mpvengine.h
    src/webmdurationprobe.cpp
    src/webmdurationprobe.h
    src/mp4timelineprobe.cpp
    src/mp4timelineprobe.h
    src/mp4playbacknormalizer.cpp
    src/mp4playbacknormalizer.h
    src/playerwindow.cpp
    src/playerwindow.h
    src/playlistwindow.cpp
    src/playlistwindow.h
    SYplayer.rc
)

target_include_directories(SYplayer PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv/include")

target_link_libraries(SYplayer PRIVATE Qt6::Widgets Qt6::Network Qt6::Concurrent ole32 oleaut32 propsys uuid shell32 dwmapi dxgi)
target_compile_definitions(SYplayer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WINVER=0x0A00 _WIN32_WINNT=0x0A00)
if(MSVC)
    target_compile_options(SYplayer PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_compile_options(SYplayer PRIVATE $<$<CONFIG:Release>:/O2>)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(SYplayerMp4EditListRegression
        tests/mp4_editlist_tkhd_rounding_test.cpp
        src/mp4playbacknormalizer.cpp
        src/mp4playbacknormalizer.h
    )
    target_include_directories(SYplayerMp4EditListRegression PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(SYplayerMp4EditListRegression PRIVATE Qt6::Core)
    target_compile_definitions(SYplayerMp4EditListRegression PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    )
    if(MSVC)
        target_compile_options(SYplayerMp4EditListRegression PRIVATE
            /W4 /permissive- /EHsc /utf-8
        )
    endif()
    add_test(
        NAME Mp4EditListTkhdOneTickRegression
        COMMAND SYplayerMp4EditListRegression
    )

    add_executable(SYplayerMp4TimelineProbeRegression
        tests/mp4_timeline_probe_sidx_keyframe_test.cpp
        src/mp4timelineprobe.cpp
        src/mp4timelineprobe.h
    )
    target_include_directories(SYplayerMp4TimelineProbeRegression PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(SYplayerMp4TimelineProbeRegression PRIVATE Qt6::Core)
    target_compile_definitions(SYplayerMp4TimelineProbeRegression PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    )
    if(MSVC)
        target_compile_options(SYplayerMp4TimelineProbeRegression PRIVATE
            /W4 /permissive- /EHsc /utf-8
        )
    endif()
    add_test(
        NAME Mp4TimelineProbeSidxKeyframeRegression
        COMMAND SYplayerMp4TimelineProbeRegression
    )
endif()
