module;
#include <QGuiApplication>

export module reliquary.application;

export namespace reliquary {
QGuiApplication desktopApplication(int &argc, char **argv);
}
