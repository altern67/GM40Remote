QT       += core gui testlib testlib widgets quickwidgets
QT       -= widgets

CONFIG   += c++17 console testcase
CONFIG   -= app_bundle

TARGET = GM40_Tests
TEMPLATE = app

LIBS += -lasound
INCLUDEPATH += ..

HEADERS += \
    ../presetdata.h \
    ../gm40storage.h \
    ../gm40midicontroller.h \
    ../mainwindow.h \
    ../settingsdialog.h \
    ../presetselectordialog.h \
    ../shortcutsdialog.h \
    ../libraryeditordialog.h

SOURCES += \
    test_gm40.cpp \
    ../gm40storage.cpp \
    ../gm40midicontroller.cpp \
    ../mainwindow.cpp \
    ../settingsdialog.cpp \
    ../presetselectordialog.cpp \
    ../shortcutsdialog.cpp \
    ../libraryeditordialog.cpp

FORMS += \
    ../mainwindow.ui \
    ../settingsdialog.ui \
    ../presetselectordialog.ui \
    ../shortcutsdialog.ui \
    ../libraryeditordialog.ui

RESOURCES += \
    ../ressources.qrc
