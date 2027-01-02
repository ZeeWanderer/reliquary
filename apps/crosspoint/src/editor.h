#pragma once
class Desk;
class QQmlApplicationEngine;
class QString;
class QWindow;
void loadEditor(QQmlApplicationEngine &engine, Desk &desk, int page = -1);
bool presentEditor(QWindow *editor, const QString &action, const QString &token);
void watchEditorRecovery(Desk &desk, QWindow *editor);
