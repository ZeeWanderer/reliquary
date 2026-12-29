#pragma once
#include "historymodel.h"
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <memory>

class Browser final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *workspace READ workspace CONSTANT)
    Q_PROPERTY(QObject *repositories READ repositories CONSTANT)
    Q_PROPERTY(QVariantList split READ split NOTIFY comparisonChanged)
    Q_PROPERTY(QVariantMap unifiedLayout READ unifiedLayout NOTIFY comparisonChanged)
    Q_PROPERTY(QVariantMap splitLayout READ splitLayout NOTIFY comparisonChanged)
    Q_PROPERTY(bool firstParent READ firstParent NOTIFY historyChanged)
    Q_PROPERTY(bool topology READ topology NOTIFY historyChanged)
    Q_PROPERTY(QVariantMap endpoints READ endpoints NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap range READ range NOTIFY rangeChanged)
    Q_PROPERTY(QString comparisonBase READ comparisonBase NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(QStringList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(QVariantMap tabOwners READ tabOwners NOTIFY projectChanged)
    Q_PROPERTY(int current READ current NOTIFY projectChanged)
    Q_PROPERTY(QString branch READ branch NOTIFY projectChanged)
    Q_PROPERTY(QString headBranch READ headBranch NOTIFY projectChanged)
    Q_PROPERTY(QString upstream READ upstream NOTIFY projectChanged)
    Q_PROPERTY(QString tracking READ tracking NOTIFY projectChanged)
    Q_PROPERTY(QString divergence READ divergence NOTIFY projectChanged)
    Q_PROPERTY(bool branchFocused READ branchFocused NOTIFY historyChanged)
    Q_PROPERTY(QStringList filters READ filters NOTIFY historyChanged)
    Q_PROPERTY(QString reference READ reference NOTIFY historyChanged)
    Q_PROPERTY(QStringList remotes READ remotes NOTIFY projectChanged)
    Q_PROPERTY(QVariantMap sections READ sections NOTIFY sectionsChanged)
    Q_PROPERTY(QVariantMap disclosures READ disclosures NOTIFY disclosuresChanged)
    Q_PROPERTY(QString head READ head NOTIFY projectChanged)
    Q_PROPERTY(QVariantList refs READ refs NOTIFY projectChanged)
    Q_PROPERTY(bool refsTruncated READ refsTruncated NOTIFY projectChanged)
    Q_PROPERTY(QString scope READ scope NOTIFY historyChanged)
    Q_PROPERTY(HistoryModel *history READ history NOTIFY historyChanged)
    Q_PROPERTY(QVariantMap commit READ commit NOTIFY selectionChanged)
    Q_PROPERTY(int selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int parentIndex READ parentIndex NOTIFY selectionChanged)
    Q_PROPERTY(QString message READ message NOTIFY detailsChanged)
    Q_PROPERTY(bool boundary READ boundary NOTIFY detailsChanged)
    Q_PROPERTY(QVariantList files READ files NOTIFY detailsChanged)
    Q_PROPERTY(int pendingFile READ pendingFile NOTIFY activityChanged)
    Q_PROPERTY(int file READ file NOTIFY comparisonChanged)
    Q_PROPERTY(QVariant comparison READ comparison NOTIFY comparisonChanged)
    Q_PROPERTY(QVariantList lines READ lines NOTIFY comparisonChanged)
    Q_PROPERTY(QVariantMap media READ media NOTIFY comparisonChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY comparisonChanged)
    Q_PROPERTY(bool snapshotLimited READ snapshotLimited NOTIFY comparisonChanged)
    Q_PROPERTY(QString previewLimit READ previewLimit NOTIFY comparisonChanged)
    Q_PROPERTY(QString error READ error NOTIFY activityChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY activityChanged)
public:
    static void configureUi();
    Browser();
    QObject *workspace() const;
    QObject *repositories() const;
    void remember(bool enabled,bool activateLast=true);
    QVariantList split() const;
    QVariantMap unifiedLayout() const;
    QVariantMap splitLayout() const;
    QString comparisonBase() const;
    QVariantMap endpoints() const;
    QVariantMap range() const;
    Q_INVOKABLE void compareRefs(const QVariantMap &base,const QVariantMap &target);
    Q_INVOKABLE void readRange();
    bool firstParent() const;
    bool topology() const;
    Q_INVOKABLE void historyOptions(bool firstParent,bool topology);
    Q_INVOKABLE void compareTo(const QString &id);
    Q_INVOKABLE void swapComparison();
    Q_INVOKABLE void search(const QString &mode,const QString &query,const QString &scope={});
    Q_INVOKABLE void followFile(const QString &path,bool fromHead=false);
    Q_INVOKABLE void filterRef(const QString &ref,int sign);
    QStringList filters() const;
    Q_INVOKABLE void clearSearch();
    QVariantMap revision() const;
    Q_INVOKABLE void explore(const QString &folder);
    Q_INVOKABLE void followBlame(int line,bool back);
    Q_INVOKABLE void readFile(const QString &file,bool blame);
    Q_INVOKABLE Browser *inspector(const QVariantMap &commit,bool working);
    Q_INVOKABLE void dismissRevision();
    Q_INVOKABLE void copyCommits(const QStringList &ids,const QString &field);
    Q_INVOKABLE void savePatches(const QString &root,const QStringList &ids,const QUrl &url);
    Q_INVOKABLE void saveStash(const QString &root,const QString &id,const QUrl &url);
    Q_INVOKABLE void saveRevision(const QString &root,const QString &id,const QString &file,const QUrl &url,bool external);
    Q_INVOKABLE void moveTab(int from,int to);
    ~Browser() override;
    QStringList tabs() const;
    QVariantMap tabOwners() const;
    int current() const;
    QString branch() const;
    QString headBranch() const;
    QString head() const;
    QString divergence() const;
    QString upstream() const;
    QString tracking() const;
    bool branchFocused() const;
    Q_INVOKABLE void focusBranch(bool enabled);
    QString reference() const;
    QStringList remotes() const;
    QVariantMap sections() const;
    QVariantMap disclosures() const;
    Q_INVOKABLE void disclose(const QString &group, bool expanded);
    Q_INVOKABLE void requestSection(const QString &group,bool visible,bool expanded);
    Q_INVOKABLE void saveReview(const QVariantMap &position);
    Q_INVOKABLE void visitProject(const QString &path);
    QVariantList refs() const;
    bool refsTruncated() const;
    QString scope() const;
    HistoryModel *history() const;
    QVariantMap commit() const;
    Q_INVOKABLE QVariantList comparisonChoices() const;
    int selected() const;
    int parentIndex() const;
    QString message() const;
    bool boundary() const;
    QVariantList files() const;
    int file() const;
    int pendingFile() const;
    QVariant comparison() const;
    QVariantList lines() const;
    QVariantMap media() const;
    QString summary() const;
    bool snapshotLimited() const;
    QString previewLimit() const;
    QString error() const;
    bool busy() const;

    Q_INVOKABLE void open(const QString &path);
    Q_INVOKABLE void trust(const QString &path);
    Q_INVOKABLE bool openProjects(const QStringList &paths,int active=-1);
    Q_PROPERTY(QStringList dropFailures READ dropFailures NOTIFY activityChanged)
    QStringList dropFailures() const;
    Q_INVOKABLE void openFolders(const QList<QUrl> &urls);
    Q_INVOKABLE void dismissDropFailures();
    Q_INVOKABLE void openFolder(const QUrl &url);
    Q_INVOKABLE void activate(int tab);
    Q_INVOKABLE void closeTab(int tab);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void browse(int ref);
    Q_INVOKABLE void select(int index, int parentIndex=0);
    Q_INVOKABLE void compare(int index);
    Q_INVOKABLE void back();
    Q_INVOKABLE void copyId();
    Q_INVOKABLE void openDiff();
    Q_INVOKABLE QVariantMap patchTarget() const;
    Q_INVOKABLE void copyPatch();
    Q_INVOKABLE void exportPatch(const QVariantMap &expected,const QUrl &url);
    Q_INVOKABLE void openAppFolder(bool cache);
    Q_INVOKABLE void loadPublicKeys();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void reveal(const QString &id,const QString &base={});
signals:
    void folderFailed(bool cache);
    void publicKeysReady(const QVariantList &keys, const QString &warning);
    void revealRow(int row);
    void leavingReview();
    void restoreReview(const QVariantMap &position);
    void sectionsChanged();
    void disclosuresChanged();
    void revisionChanged();
    void tabsChanged();
    void projectChanged();
    void refreshSections();
    void historyChanged();
    void selectionChanged();
    void rangeChanged();
    void detailsChanged();
    void comparisonChanged();
    void activityChanged();
    void ownershipReview(const QString &path);
private:
    bool loadingKeys = false;
    void load(const QString &path,bool preserve,bool external=false);
    struct State;
    std::unique_ptr<State> state;
};
