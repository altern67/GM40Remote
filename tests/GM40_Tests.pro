QT += testlib widgets quickwidgets

CONFIG += c++17 console warn_on
CONFIG -= app_bundle

TARGET = GM40_Tests
TEMPLATE = app

INCLUDEPATH += ..
LIBS += -lasound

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
