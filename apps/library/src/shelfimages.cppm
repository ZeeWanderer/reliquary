module;
#include <QQmlEngine>

export module library.shelfimages;
export import library.covers;

// The engine takes ownership of the cover provider.
export void installShelfImages(QQmlEngine &engine, Covers *covers);
