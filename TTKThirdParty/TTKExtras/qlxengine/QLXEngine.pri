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

QT += network
CONFIG += warn_off

QMAKE_CFLAGS += -std=gnu11
win32:DEFINES += WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0600

INCLUDEPATH += $$PWD

HEADERS += \
    $$PWD/request.h \
    $$PWD/qlxengine.h

SOURCES += \
    $$PWD/request.cpp \
    $$PWD/js_engine.cpp \
    $$PWD/qlxengine.cpp \
    $$PWD/quickjs/dtoa.c \
    $$PWD/quickjs/libregexp.c \
    $$PWD/quickjs/libunicode.c \
    $$PWD/quickjs/quickjs.c
