# ***************************************************************************
# * This file is part of the TTK Music Player project
# * Copyright (C) 2015 - 2026 Greedysky Studio
#
# * This program is free software; you can redistribute it and/or modify
# * it under the terms of the GNU General Public License as published by
# * the Free Software Foundation; either version 3 of the License, or
# * (at your option) any later version.
#
# * This program is distributed in the hope that it will be useful,
# * but WITHOUT ANY WARRANTY; without even the implied warranty of
# * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# * GNU General Public License for more details.
#
# * You should have received a copy of the GNU General Public License along
# * with this program; If not, see <http://www.gnu.org/licenses/>.
# ***************************************************************************

cmake_minimum_required(VERSION 3.18.0)

project(TTKExtras)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O3 -std=gnu11")

set(TTK_WEB_MODULE "0")
if(TTK_QT_VERSION VERSION_EQUAL "5")
  set(QT_WEBKIT_MODULE_NAME "libQt5WebKitWidgets")
  set(QT_WEBENGINE_MODULE_NAME "libQt5WebEngineWidgets")
elseif(TTK_QT_VERSION VERSION_EQUAL "6")
  set(QT_WEBENGINE_MODULE_NAME "libQt6WebEngineWidgets")
endif()

macro(query_webkit MODULE)
  find_library(QT_WEBKIT_MODULE
    NAMES ${MODULE}
    PATHS ${QT_INSTALL_LIBS}
  )

  string(REGEX MATCH "${QT_WEBKIT_MODULE_NAME}" QT_WEBKIT_NAME_FILTER ${QT_WEBKIT_MODULE})
  string(COMPARE EQUAL "${QT_WEBKIT_NAME_FILTER}" "${QT_WEBKIT_MODULE_NAME}" QT_RESULT)

  if(${QT_RESULT})
    find_package(Qt5WebKit REQUIRED)
    find_package(Qt5WebKitWidgets REQUIRED)
    set(TTK_WEB_MODULE "2")
    add_definitions(-DTTK_WEBKIT)
    message(STATUS "Found Qt web component, build in KuGou module by Qt webkit :" ${QT_WEBKIT_MODULE})
  else()
    message(STATUS "Not found Qt webkit")
  endif()
endmacro()


macro(query_webengine MODULE)
  find_library(QT_WEBENGINE_MODULE
    NAMES ${MODULE}
    PATHS ${QT_INSTALL_LIBS}
  )

  string(REGEX MATCH "${QT_WEBENGINE_MODULE_NAME}" QT_WEBENGINE_NAME_FILTER ${QT_WEBENGINE_MODULE})
  string(COMPARE EQUAL "${QT_WEBENGINE_NAME_FILTER}" "${QT_WEBENGINE_MODULE_NAME}" QT_RESULT)

  if(${QT_RESULT})
    if(TTK_QT_VERSION VERSION_EQUAL "5")
      find_package(Qt5WebEngineWidgets REQUIRED)
    elseif(TTK_QT_VERSION VERSION_EQUAL "6")
      find_package(Qt6WebEngineWidgets REQUIRED)
    endif()
    set(TTK_WEB_MODULE "3")
    add_definitions(-DTTK_WEBENGINE)
    message(STATUS "Found Qt web component, build in KuGou module by Qt webengine :" ${QT_WEBENGINE_MODULE})
  else()
    message(STATUS "Not found Qt webengine")
  endif()
endmacro()


if(WIN32)
  set(TTK_WEB_MODULE "1")
  add_definitions(-DTTK_MINIBLINK)
  message(STATUS "Found Qt web component, build in KuGou module by Qt miniblink")
else()
  if(TTK_QT_VERSION VERSION_GREATER "4")
    if(APPLE)
      query_webkit(${QT_WEBKIT_MODULE_NAME}.dylib)
      if(TTK_WEB_MODULE STREQUAL "0")
        query_webengine(${QT_WEBENGINE_MODULE_NAME}.dylib)
      endif()
    else()
      if(TTK_QT_VERSION VERSION_EQUAL "5")
        query_webkit(${QT_WEBKIT_MODULE_NAME}.so)
      endif()
      if(TTK_WEB_MODULE STREQUAL "0")
        query_webengine(${QT_WEBENGINE_MODULE_NAME}.so)
      endif()
    endif()
  else()
    set(QT_USE_QTWEBKIT ON)
    set(TTK_WEB_MODULE "1")
    add_definitions(-DTTK_WEBKIT)
    message(STATUS "Found Qt web component, build in KuGou module by Qt webkit")
  endif()
endif()

#
set(ALGORITHM_HEADER_FILES
  qalgorithm/aes.h
  qalgorithm/aes_locl.h
  qalgorithm/cbc128.h
  qalgorithm/deswrapper.h
  qalgorithm/aeswrapper.h
  qalgorithm/imagewrapper.h
)

set(ALGORITHM_SOURCE_FILES
  qalgorithm/aes_cbc.cpp
  qalgorithm/aes_core.cpp
  qalgorithm/aes_ecb.cpp
  qalgorithm/cbc128.cpp
  qalgorithm/deswrapper.cpp
  qalgorithm/aeswrapper.cpp
  qalgorithm/imagewrapper.cpp
)

#
set(DLNA_HEADER_FILES
  qdlna/qdlna.h
  qdlna/qdlnaclient.h
  qdlna/qdlnafinder.h
  qdlna/qdlnaservice.h
  qdlna/qdlnaxml.h
  qdlna/qdlnafileserver.h
)

set(DLNA_SOURCE_FILES
  qdlna/qdlna.cpp
  qdlna/qdlnaclient.cpp
  qdlna/qdlnafinder.cpp
  qdlna/qdlnaxml.cpp
  qdlna/qdlnafileserver.cpp
)

#
set(HTTPSERVER_HEADER_FILES
  qhttpserver/http_parser.h
  qhttpserver/qhttpconnection.h
  qhttpserver/qhttprequest.h
  qhttpserver/qhttpresponse.h
  qhttpserver/qhttpserver.h
  qhttpserver/qhttpserverfwd.h
)

set(HTTPSERVER_SOURCE_FILES
  qhttpserver/http_parser.c
  qhttpserver/qhttpconnection.cpp
  qhttpserver/qhttprequest.cpp
  qhttpserver/qhttpresponse.cpp
  qhttpserver/qhttpserver.cpp
)

#
set(LXENGINE_HEADER_FILES
  qlxengine/js_engine.h
  qlxengine/request.h
  qlxengine/qlxengine.h
)

set(LXENGINE_SOURCE_FILES
  qlxengine/js_engine.cpp
  qlxengine/request.cpp
  qlxengine/qlxengine.cpp
  qlxengine/quickjs/dtoa.c
  qlxengine/quickjs/libregexp.c
  qlxengine/quickjs/libunicode.c
  qlxengine/quickjs/quickjs.c
)

if(MINGW AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_EQUAL "8.1.0")
  # GCC 8.1 emits invalid SEH unwind offsets for this file at -O2 and -O3.
  set_source_files_properties(qlxengine/quickjs/quickjs.c PROPERTIES COMPILE_OPTIONS "-O1")
endif()

if(WIN32)
  add_definitions(-DWIN32_LEAN_AND_MEAN)
  add_definitions(-D_WIN32_WINNT=0x0601)
endif()

#
set(SYNC_HEADER_FILES
  qsync/qsyncconfig.h
  qsync/qsyncdataitem.h
  qsync/qsyncutils.h
  qsync/qsyncdatainterface.h
  qsync/qsynclistdata.h
  qsync/qsyncdeletedata.h
  qsync/qsyncuploaddata.h
  qsync/qsyncdownloaddata.h
)

set(SYNC_SOURCE_FILES
  qsync/qsyncconfig.cpp
  qsync/qsyncutils.cpp
  qsync/qsyncdatainterface.cpp
  qsync/qsynclistdata.cpp
  qsync/qsyncdeletedata.cpp
  qsync/qsyncuploaddata.cpp
  qsync/qsyncdownloaddata.cpp
)

#
set(JSON_HEADER_FILES
  qjson/json.h
  qjson/QJsonArray.h
  qjson/QJsonDocument.h
  qjson/QJsonDummy.h
  qjson/QJsonObject.h
  qjson/QJsonParseError.h
  qjson/QJsonValue.h
  qjson/QJsonValueRef.h
  qjson/QJsonParser.h
  qjson/QJsonRoot.h
)

set(JSON_SOURCE_FILES
  qjson/QJsonArray.cpp
  qjson/QJsonDocument.cpp
  qjson/QJsonDummy.cpp
  qjson/QJsonObject.cpp
  qjson/QJsonParseError.cpp
  qjson/QJsonValue.cpp
  qjson/QJsonValueRef.cpp
  qjson/QJsonParser.cpp
)

#
set(KUGOU_HEADER_FILES
  qkugou/qkugouurl.h
  qkugou/qkugouwindow.h
  qkugou/qkugouuiobject.h
)

set(KUGOU_SOURCE_FILES
  qkugou/qkugouurl.cpp
  qkugou/qkugouwindow.cpp
)

if(WIN32)
  list(APPEND KUGOU_HEADER_FILES qkugou/miniblink/miniblink.h)
  list(APPEND KUGOU_SOURCE_FILES qkugou/miniblink/miniblink.cpp)
endif()

#
set(RENCODE_HEADER_FILES
  qrencode/bitstream.h
  qrencode/config.h
  qrencode/mask.h
  qrencode/mmask.h
  qrencode/mqrspec.h
  qrencode/qrencode_inner.h
  qrencode/qrencode.h
  qrencode/qrinput.h
  qrencode/qrspec.h
  qrencode/rscode.h
  qrencode/rsecc.h
  qrencode/split.h
  qrencode/qrcodewidget.h
)

set(RENCODE_SOURCE_FILES
  qrencode/bitstream.c
  qrencode/mask.c
  qrencode/mmask.c
  qrencode/mqrspec.c
  qrencode/qrencode.c
  qrencode/qrinput.c
  qrencode/qrspec.c
  qrencode/rscode.c
  qrencode/rsecc.c
  qrencode/split.c
  qrencode/qrcodewidget.cpp
)

#
set(SHORTCUT_HEADER_FILES
  qshortcut/qglobalshortcut.h
  qshortcut/qglobalshortcut_p.h
)

set(SHORTCUT_SOURCE_FILES
  qshortcut/qglobalshortcut.cpp
)

set(QT_LINK_LIBS TTKLibrary TTKUi)

if(WIN32)
  list(APPEND SHORTCUT_SOURCE_FILES qshortcut/qglobalshortcut_win.cpp ${PROJECT_NAME}.rc)
elseif(APPLE)
  set(MACOS_VERSION "unknown")
  execute_process(COMMAND /usr/libexec/PlistBuddy -c "Print ProductVersion" /System/Library/CoreServices/SystemVersion.plist OUTPUT_VARIABLE MACOS_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
  message(STATUS "Detected macOS version: ${MACOS_VERSION}")

  # macOS version greater than 10.5 use qglobalshortcut_osx.cpp
  # see https://leopard-adc.pepas.com/documentation/Carbon/Reference/KeyboardLayoutServices/Reference/reference.html
  if(MACOS_VERSION VERSION_GREATER_EQUAL "10.5")
    list(APPEND SHORTCUT_SOURCE_FILES qshortcut/qglobalshortcut_osx.cpp)
  else()
    list(APPEND SHORTCUT_SOURCE_FILES qshortcut/qglobalshortcut_mac.cpp)
  endif()

  # qglobalshortcut_mac.cpp needs this.
  # Notice, it cannot work on recent macOS versions,
  # so either additional implementation is needed, using
  # modern API, or at least a dummy fallback.
  list(APPEND QT_LINK_LIBS "-framework Carbon")
else()
  list(APPEND SHORTCUT_SOURCE_FILES qshortcut/qglobalshortcut_x11.cpp)
endif()

set(HEADER_FILES
  ${ALGORITHM_HEADER_FILES}
  ${DLNA_HEADER_FILES}
  ${HTTPSERVER_HEADER_FILES}
  ${LXENGINE_HEADER_FILES}
  ${SYNC_HEADER_FILES}
  ${JSON_HEADER_FILES}
  ${KUGOU_HEADER_FILES}
  ${RENCODE_HEADER_FILES}
  ${SHORTCUT_HEADER_FILES}
)

set(SOURCE_FILES
  ${ALGORITHM_SOURCE_FILES}
  ${DLNA_SOURCE_FILES}
  ${HTTPSERVER_SOURCE_FILES}
  ${LXENGINE_SOURCE_FILES}
  ${SYNC_SOURCE_FILES}
  ${JSON_SOURCE_FILES}
  ${KUGOU_SOURCE_FILES}
  ${RENCODE_SOURCE_FILES}
  ${SHORTCUT_SOURCE_FILES}
)

if(TTK_QT_VERSION VERSION_EQUAL "4")
  qt4_wrap_cpp(MOC_FILES ${HEADER_FILES})

  if(WIN32)
    list(APPEND QT_LINK_LIBS user32)
  else()
    list(APPEND QT_LINK_LIBS ${QT_QTWEBKIT_LIBRARY})
  endif()

  list(APPEND QT_LINK_LIBS ${QT_QTCORE_LIBRARY} ${QT_QTGUI_LIBRARY} ${QT_QTNETWORK_LIBRARY} ${QT_QTXML_LIBRARY})
elseif(TTK_QT_VERSION VERSION_EQUAL "5")
  qt5_wrap_cpp(MOC_FILES ${HEADER_FILES})

  if(WIN32)
    list(APPEND QT_LINK_LIBS user32)
  else()
    if(TTK_WEB_MODULE STREQUAL "2")
      list(APPEND QT_LINK_LIBS Qt5::WebKit Qt5::WebKitWidgets)
    elseif(TTK_WEB_MODULE STREQUAL "3")
      list(APPEND QT_LINK_LIBS Qt5::WebEngineWidgets)
    else()
      message(STATUS "Not found Qt web component, build in KuGou module by none web component")
    endif()

    if(NOT APPLE)
      list(APPEND QT_LINK_LIBS Qt5::X11Extras)
    endif()
  endif()

  list(APPEND QT_LINK_LIBS Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Xml)
elseif(TTK_QT_VERSION VERSION_EQUAL "6")
  qt6_wrap_cpp(MOC_FILES ${HEADER_FILES})

  if(WIN32)
    list(APPEND QT_LINK_LIBS user32)
  else()
    if(TTK_WEB_MODULE STREQUAL "3")
      list(APPEND QT_LINK_LIBS Qt6::WebEngineWidgets)
    else()
      message(STATUS "Not found Qt web component, build in KuGou module by none web component")
    endif()
  endif()

  list(APPEND QT_LINK_LIBS Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Xml)
endif()

if(TTK_BUILD_SHARED)
  add_library(${PROJECT_NAME} SHARED ${SOURCE_FILES} ${HEADER_FILES} ${MOC_FILES})
else()
  add_library(${PROJECT_NAME} STATIC ${SOURCE_FILES} ${HEADER_FILES} ${MOC_FILES})
endif()
target_link_libraries(${PROJECT_NAME} ${QT_LINK_LIBS})
