#pragma once
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <memory>

class Workspace final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString root READ root NOTIFY sectionChanged)
    Q_PROPERTY(QString section READ section NOTIFY sectionChanged)
    Q_PROPERTY(bool bare READ bare NOTIFY sectionChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY activityChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY activityChanged)
    Q_PROPERTY(QString transfer READ transfer NOTIFY activityChanged)
    Q_PROPERTY(bool writing READ writing NOTIFY activityChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY activityChanged)
    Q_PROPERTY(QString previewError READ previewError NOTIFY activityChanged)
    Q_PROPERTY(QString error READ error NOTIFY activityChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY activityChanged)
    Q_PROPERTY(QVariantMap incidents READ incidents NOTIFY activityChanged)
    Q_PROPERTY(QVariantMap recoveries READ recoveries NOTIFY filesChanged)
    Q_PROPERTY(QStringList log READ log NOTIFY activityChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    Q_PROPERTY(int changeCount READ changeCount NOTIFY talliesChanged)
    Q_PROPERTY(int stashCount READ stashCount NOTIFY talliesChanged)
    Q_PROPERTY(bool reviewHeld READ reviewHeld WRITE setReviewHeld)
    Q_PROPERTY(bool tallyVisible READ tallyVisible WRITE setTallyVisible)
    Q_PROPERTY(QVariantList stashes READ stashes NOTIFY filesChanged)
    Q_PROPERTY(int stash READ stash NOTIFY filesChanged)
    Q_PROPERTY(QString sequenceProgress READ sequenceProgress NOTIFY filesChanged)
    Q_PROPERTY(QString operation READ operation NOTIFY filesChanged)
    Q_PROPERTY(int pendingFile READ pendingFile NOTIFY activityChanged)
    Q_PROPERTY(int file READ file NOTIFY fileChanged)
    Q_PROPERTY(QVariant comparison READ comparison NOTIFY previewChanged)
    Q_PROPERTY(QVariantList lines READ lines NOTIFY previewChanged)
    Q_PROPERTY(QVariantList split READ split NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap unifiedLayout READ unifiedLayout NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap splitLayout READ splitLayout NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap media READ media NOTIFY previewChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY previewChanged)
    Q_PROPERTY(bool snapshotLimited READ snapshotLimited NOTIFY previewChanged)
    Q_PROPERTY(QString previewLimit READ previewLimit NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap conflict READ conflict NOTIFY previewChanged)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(bool recovered READ recovered NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap context READ context NOTIFY contextChanged)
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap diffOptions READ diffOptions NOTIFY diffOptionsChanged)
    Q_PROPERTY(QVariantMap prefs READ prefs NOTIFY preferencesChanged)
public:
    Workspace();
    ~Workspace() override;
    void attach(const QString &root, const QString &branch, const QString &head, bool bare,
                bool loaded, const QString &operation, const QString &gitDir, const QString &commonDir);
    void remember(bool enabled);
    QString root() const;
    QString section() const;
    bool bare() const;
    bool busy() const;
    bool scanning() const;
    bool writing() const;
    QString transfer() const;
    Q_INVOKABLE void stopTransfer();
    Q_INVOKABLE bool needsSave() const;
    Q_INVOKABLE void flushForClose(int ticket);
    bool stale() const;
    QString previewError() const;
    QString error() const;
    QString notice() const;
    QVariantMap incidents() const;
    QVariantMap recoveries() const;
    QStringList log() const;
    QVariantList files() const;
    int changeCount() const;
    int stashCount() const;
    bool tallyVisible() const;
    bool reviewHeld() const;
    void setReviewHeld(bool held);
    void setBrowsing(bool active);
    void recheckRefs();
    void forgetReads(const QString &root);
    void setTallyVisible(bool visible);
    QVariantList stashes() const;
    int stash() const;
    QString sequenceProgress() const;
    QString operation() const;
    int file() const;
    int pendingFile() const;
    QVariant comparison() const;
    QVariantList lines() const;
    QVariantList split() const;
    QVariantMap unifiedLayout() const;
    QVariantMap splitLayout() const;
    QVariantMap media() const;
    QString summary() const;
    bool snapshotLimited() const;
    QString previewLimit() const;
    QVariantMap conflict() const;
    QString draft() const;
    bool recovered() const;
    QVariantMap context() const;
    QVariantMap prefs() const;
    QVariantMap options() const;
    Q_INVOKABLE void loadOptions();
    Q_INVOKABLE bool shareIssue(const QString &path,const QString &expected,const QVariantMap &rule,bool remove);
    Q_INVOKABLE int loadProfile(const QString &kind,const QString &file);
    Q_INVOKABLE void visitThemes();
    Q_INVOKABLE QVariantMap preferenceSnapshot(const QString &path);
    Q_INVOKABLE bool saveSettings(const QString &path,const QVariantMap &expected,
                                  const QVariantMap &defaults,const QVariantMap &overrides);
    void setDraft(const QString &text);
    Q_INVOKABLE void acceptDraft();
    Q_INVOKABLE void editResolution(const QString &text);
    QVariantMap diffOptions() const;
    Q_INVOKABLE void setDiffOptions(const QVariantMap &values);
    Q_INVOKABLE void openDiff();
    void compareObjects(const QString &before,const QString &after,const QString &name);
    Q_INVOKABLE QVariantMap patchTarget() const;
    Q_INVOKABLE void exportPatch(const QVariantMap &expected,const QUrl &url,int hunk=-1,const QVariantList &lines={});
    Q_INVOKABLE void copyPatch(int hunk=-1,const QVariantList &lines={});
    void savePrefs(const QVariantMap &values);
    Q_INVOKABLE void show(const QString &section);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void choose(int index);
    Q_INVOKABLE void chooseStash(int index);
    Q_INVOKABLE void prepare(const QString &action,const QVariantMap &target={});
    Q_INVOKABLE void run(const QString &verb, const QVariantMap &params = {});
    Q_INVOKABLE void startProject(const QString &path, const QString &url, const QString &branch, int depth,const QString &group={},bool initialize=false);
    Q_INVOKABLE QString localFile(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE bool validIssue(const QVariantMap &rule) const;
    Q_INVOKABLE QVariantList issueLinks(const QString &message) const;
    Q_INVOKABLE QVariantList matchIssues(const QString &message,const QVariantList &rules) const;
    Q_INVOKABLE int loadDestinations(bool includeRemotes,const QString &only={});
    Q_INVOKABLE void visitRemote(const QString &name,const QString &expected,const QString &source={},const QString &base={},const QString &local={});
    Q_INVOKABLE int readGitSettings(const QString &path,bool local);
    Q_INVOKABLE void writeGitSetting(const QString &path,bool local,const QVariantMap &expected,const QString &value,bool remove);
    Q_INVOKABLE void launch(const QString &tool, const QString &target = {},const QString &editor = {});
    Q_INVOKABLE void clearNotice();
    Q_INVOKABLE QString newActionId() const;
    Q_INVOKABLE int inspectPrograms(const QVariantMap &values);
    Q_INVOKABLE QStringList editorModes(const QString &program) const;
    Q_INVOKABLE QVariantList terminalPresets() const;
    Q_INVOKABLE QStringList messages() const;
    Q_INVOKABLE void clearMessages();
    Q_INVOKABLE void forgetOperation(int index,const QString &expected);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void checkUpdates();
    Q_INVOKABLE bool locked(const QString &path) const;
signals:
    void sectionChanged();
    void filesChanged();
    void talliesChanged();
    void fileChanged();
    void previewChanged();
    void activityChanged();
    void draftChanged();
    void contextChanged();
    void preferencesChanged();
    void settingsSaved(bool stale,const QString &problem);
    void closeReady(int ticket,bool saved);
    void programsReady(int ticket,const QVariantMap &data);
    void diffOptionsChanged();
    void optionsChanged();
    void gitSettingsReady(int ticket,const QVariantMap &data,const QString &error);
    void profileReady(int ticket,const QVariantMap &data);
    void destinationsReady(const QVariantMap &destinations);
    void prepared(const QString &action);
    void projectReady(const QString &path,const QString &group);
    void referencesChanged();
    void declarationsInvalidated(const QString &root);
    void modulesChanged();
    void refreshingPreview();
    void changedHead(const QString &path);
    void completed(const QString &action,bool success);
private:
    void applySettings();
    void loadPreview(int index,bool restyle);
    struct State;
    std::unique_ptr<State> d;
};
