#pragma once
#include <QAbstractListModel>
#include <QVariantMap>
#include <memory>
class QNetworkAccessManager;

class Drawer final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QVariantMap preferences READ preferences NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QAbstractItemModel *trayModel READ trayModel CONSTANT)
    Q_PROPERTY(int trayCount READ trayCount NOTIFY trayChanged)
    Q_PROPERTY(QVariantMap folderRows READ folderRows NOTIFY trayChanged)
    Q_PROPERTY(int traySelection READ traySelection NOTIFY traySelectionChanged)
    Q_PROPERTY(bool suspended READ suspended WRITE setSuspended)
    Q_PROPERTY(QVariantMap current READ current NOTIFY selectionChanged)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY resultsChanged)
    Q_PROPERTY(int total READ total NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap kindCounts READ kindCounts NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap archivedCounts READ archivedCounts NOTIFY resultsChanged)
    Q_PROPERTY(int reviews READ reviews NOTIFY resultsChanged)
    Q_PROPERTY(QObject *git READ gitPanel CONSTANT)
    Q_PROPERTY(QObject *drafts READ drafts CONSTANT)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(bool tmdbConfigured READ tmdbConfigured NOTIFY settingsChanged)
    Q_PROPERTY(QString activity READ activity NOTIFY activityChanged)
    Q_PROPERTY(bool refreshing READ refreshing NOTIFY busyChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY busyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY busyChanged)
public:
    enum class Mode { Desktop, Fixture };
    explicit Drawer(const QString &root, Mode mode = Mode::Desktop, QNetworkAccessManager *network = nullptr);
    ~Drawer() override;
    int rowCount(const QModelIndex &parent = {}) const override;
    QHash<int,QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariantMap current() const;
    int selected() const;
    int total() const;
    QVariantMap kindCounts() const;
    QVariantMap archivedCounts() const;
    int reviews() const;
    bool saving() const;
    bool refreshing() const;
    bool busy() const;
    bool loading() const;
    QString path() const;
    QVariantMap preferences() const;
    QVariantMap savePreferences(const QVariantMap &values, const QVariantMap &expected);
    Q_INVOKABLE void applyPreferences(const QVariantMap &values, const QVariantMap &expected,
                                      bool changeKey, const QString &key);
    Q_INVOKABLE QVariantMap decodeFinish(const QString &source) const;
    Q_INVOKABLE int importFinish(const QUrl &url);
    Q_INVOKABLE void reloadPreferences();
    QVariantList folders() const;
    Q_INVOKABLE QString saveFolder(QVariantMap folder, bool remove = false);
    Q_INVOKABLE QVariantMap member(const QString &id) const;
    Q_INVOKABLE bool markComplete(const QString &id, bool completed);
    QAbstractItemModel *trayModel() const;
    int trayCount() const;
    QVariantMap folderRows() const;
    int traySelection() const;
    Q_INVOKABLE int sourceRow(int row) const;
    Q_INVOKABLE QString folderAt(int row) const;
    Q_INVOKABLE void pickingFolder(bool picking, const QString &id);
    bool tmdbConfigured() const;
    bool saveTmdbKey(const QString &key);
    Q_INVOKABLE void openCatalogue(const QString &directory);
    Q_INVOKABLE void reload();
    QObject *gitPanel() const;
    QObject *drafts() const;
    void watch();
    bool suspended() const;
    void setSuspended(bool value);
    Q_INVOKABLE void filter(const QString &text, const QString &status, const QString &kind, const QString &order, bool reapply = false);
    Q_INVOKABLE void selectCard(const QString &id);
    Q_INVOKABLE QString rowId(int row) const;
    Q_INVOKABLE void selectRow(int row);
    Q_INVOKABLE void step(int row, bool repeat, bool back = false);
    Q_INVOKABLE bool progress(QString value, bool repeat);
    Q_INVOKABLE bool edit(const QVariantMap &changes, bool create = false, const QString &key = {});
    Q_INVOKABLE bool saveDraft(const QString &id, const QString &revision, const QVariantMap &changes);
    Q_INVOKABLE void saveAllDrafts(const QVariantMap &patches);
    Q_INVOKABLE QVariantMap draftIssue(const QVariantMap &draft, bool create) const;
    Q_INVOKABLE QString aniListId(const QString &input, const QString &kind) const;
    Q_INVOKABLE QVariantList project(const QVariantList &parts, const QString &progress);
    Q_INVOKABLE QVariantMap previewParts(const QVariantMap &base, const QVariantMap &changes) const;
    Q_INVOKABLE QVariantList previewSites(const QVariantMap &draft) const;
    Q_INVOKABLE bool checkLinks(const QStringList &links);
    Q_INVOKABLE void openLink(const QString &address);
    Q_INVOKABLE void copy(const QString &text);
    QString activity() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshVisible(bool skipSeries = false);
    Q_INVOKABLE void stopRefresh();
    Q_INVOKABLE void compare(QObject *service);
    Q_INVOKABLE bool applyEntry(QObject *service, QString id, bool changeStatus);
signals:
    void catalogueChanging();
    void pathChanged();
    void settingsChanged();
    void preferencesLoaded(const QString &error);
    void preferencesSaved(const QVariantMap &result);
    void writeFinished(bool success);
    void folderSaved(const QString &id, bool removed);
    void draftsSaved(const QStringList &keys);
    void comparisonApplied();
    void comparisonReady(const QVariantList &results);
    void finishReady(int ticket, const QVariantMap &data);
    void foldersChanged();
    void trayChanged();
    void traySelectionChanged();
    void tmdbRequired(bool all);
    void selectionChanged();
    void resultsChanged();
    void busyChanged();
    void activityChanged();
    void notice(const QString &message);
    void report(const QString &message);
    void locate(const QString &id);
private:
    struct State;
    std::unique_ptr<State> d;
    struct Scan;
    enum class Read { Reload, Choose, Watch };
    void rebuild(Scan *scan);
    void rebuildTray(bool replaced = false, int removed = -1);
    void projectRows(bool replaced = false);
    bool editSource(int source, const QVariantMap &changes, const QString &key);
    void updateSource(int source);
    void removeVisible(int row);
    void checkExternalChanges();
    void readCatalogue(const QString &directory, Read reason);
    void beginRefresh(bool all, bool skipSeries = false);
    void nextBatch();
};
