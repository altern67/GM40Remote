QT       += core gui testlib
QT       -= widgets

CONFIG   += c++17 console testcase
CONFIG   -= app_bundle

TARGET = GM40_Tests
TEMPLATE = app

LIBS += -lasound
INCLUDEPATH += ..

HEADERS += ../presetdata.h \
           ../gm40storage.h \
           ../gm40midicontroller.h

SOURCES += test_gm40.cpp \
           ../gm40storage.cpp \
           ../gm40midicontroller.cpp
