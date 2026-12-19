cmake_minimum_required(VERSION 3.16)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(WEBSTREAM "GUI streaming to browsers via WebRTC (needs GStreamer 1.24+)" ON)
option(WEBSTREAM_TLS "Serve the player over HTTPS (self-signed certificate)" ON)

set(_webstream_have_gst OFF)

if(WEBSTREAM AND NOT ANDROID)

    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(WEBSTREAM_GST QUIET IMPORTED_TARGET
            gstreamer-1.0
            gstreamer-app-1.0
            gstreamer-sdp-1.0
            gstreamer-video-1.0
            gstreamer-webrtc-1.0
        )
        if(TARGET PkgConfig::WEBSTREAM_GST)
            set(_webstream_have_gst ON)
        endif()
    endif()

    if(NOT _webstream_have_gst AND WIN32)
        set(_webstream_roots "")
        foreach(_env GSTREAMER_1_0_ROOT_MINGW_X86_64 GSTREAMER_1_0_ROOT_MSVC_X86_64)
            if(DEFINED ENV{${_env}})
                list(APPEND _webstream_roots "$ENV{${_env}}")
            endif()
        endforeach()
        file(GLOB _installed_roots "C:/gstreamer/1.0/*")
        list(APPEND _webstream_roots ${_installed_roots})

        foreach(_root IN LISTS _webstream_roots)
            if(NOT IS_DIRECTORY "${_root}")
                continue()
            endif()
            find_path(_webstream_gst_inc gst/gst.h
                      HINTS "${_root}/include/gstreamer-1.0" NO_DEFAULT_PATH)
            find_path(_webstream_glib_inc glib.h
                      HINTS "${_root}/include/glib-2.0" NO_DEFAULT_PATH)
            find_path(_webstream_glib_cfg glibconfig.h
                      HINTS "${_root}/lib/glib-2.0/include" NO_DEFAULT_PATH)
            if(NOT (_webstream_gst_inc AND _webstream_glib_inc AND _webstream_glib_cfg))
                continue()
            endif()

            set(_webstream_libs "")
            set(_webstream_libs_ok ON)
            foreach(_lib gstreamer-1.0 gstapp-1.0 gstsdp-1.0 gstvideo-1.0
                          gstwebrtc-1.0 gobject-2.0 glib-2.0)
                find_library(_webstream_lib_${_lib}
                             NAMES ${_lib} lib${_lib}
                             HINTS "${_root}/lib" NO_DEFAULT_PATH)
                if(NOT _webstream_lib_${_lib})
                    set(_webstream_libs_ok OFF)
                    break()
                endif()
                list(APPEND _webstream_libs "${_webstream_lib_${_lib}}")
            endforeach()

            if(_webstream_libs_ok)
                set(_webstream_have_gst ON)
                set(_webstream_inc
                    ${_webstream_gst_inc}
                    ${_webstream_glib_inc}
                    ${_webstream_glib_cfg})
                break()
            endif()
        endforeach()
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Network)
find_package(Qt6GuiPrivate QUIET)

set(_webstream_tls_ok OFF)
if(WEBSTREAM_TLS)
    include(CheckCXXSourceCompiles)
    set(_webstream_saved_required_libs "${CMAKE_REQUIRED_LIBRARIES}")
    set(CMAKE_REQUIRED_LIBRARIES Qt6::Network)
    check_cxx_source_compiles("
#include <QSslServer>
int main() { QSslServer server; return server.handshakeTimeout() > 0; }"
        _webstream_tls_probe)
    set(CMAKE_REQUIRED_LIBRARIES "${_webstream_saved_required_libs}")
    if(_webstream_tls_probe)
        set(_webstream_tls_ok ON)
    endif()
endif()

add_library(QWebStream STATIC
    WebStreamer.h
    webstream.qrc
)
add_library(WebStream::QWebStream ALIAS QWebStream)

target_include_directories(QWebStream PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(_webstream_have_gst)
    target_sources(QWebStream PRIVATE WebStreamer.cpp)
    target_compile_definitions(QWebStream PRIVATE WEBSTREAM_HAVE_GST)
    if(TARGET Qt6::GuiPrivate)
        target_link_libraries(QWebStream PRIVATE Qt6::GuiPrivate)
    endif()
    if(TARGET PkgConfig::WEBSTREAM_GST)
        target_link_libraries(QWebStream PRIVATE PkgConfig::WEBSTREAM_GST)
    else()
        target_include_directories(QWebStream PRIVATE ${_webstream_inc})
        target_link_libraries(QWebStream PRIVATE ${_webstream_libs})
    endif()
    if(_webstream_tls_ok)
        target_compile_definitions(QWebStream PRIVATE WEBSTREAM_TLS)
    endif()
    message(STATUS "webstream: WebRTC GUI streaming enabled (GStreamer found)")
else()
    target_sources(QWebStream PRIVATE WebStreamerStub.cpp)
    if(WEBSTREAM AND NOT ANDROID)
        message(STATUS "webstream: GStreamer not found -> building the no-op stub "
                       "(install GStreamer 1.24+ with plugins-bad/nice/srtp to enable)")
    else()
        message(STATUS "webstream: disabled for this platform")
    endif()
endif()

target_link_libraries(QWebStream PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Network
)

set_property(TARGET QWebStream APPEND PROPERTY INTERFACE_LINK_LIBRARIES
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,WebStream::QWebStream>")
