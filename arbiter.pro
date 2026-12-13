QT += core gui widgets printsupport network
CONFIG += c++14
QMAKE_CXXFLAGS += -Wall -Wextra -fstack-protector-strong -D_FORTIFY_SOURCE=2
QMAKE_LFLAGS += -Wl,-z,relro,-z,now

TARGET = arbiter_local
TEMPLATE = app

SOURCES += \
    src/main.cpp \
    src/core.cpp \
    src/secutil.cpp \
    src/setupinfo.cpp \
    src/ftp.cpp \
    src/stat.cpp \
    src/report.cpp \
    src/thread.cpp \
    src/mainwindow.cpp \
    src/dialogs.cpp

HEADERS += \
    src/core.h \
    src/secutil.h \
    src/types.h \
    src/setupinfo.h \
    src/ftp.h \
    src/stat.h \
    src/report.h \
    src/thread.h \
    src/mainwindow.h \
    src/dialogs.h
