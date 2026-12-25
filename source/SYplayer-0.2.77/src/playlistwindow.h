#pragma once
#include <QMainWindow>
#include <QVector>
#include <QStringList>
#include <QPair>
#include <QHash>
#include <QFileInfo>
#include <QUuid>
class PlayerTabs; class QListWidget; class QListWidgetItem; class QComboBox; class QLabel; class QPushButton; class QMoveEvent; class QMimeData; class QDragEnterEvent; class QDropEvent; class QCloseEvent; class QEvent; class QDragMoveEvent; class QShowEvent; class QResizeEvent; class QFocusEvent; class QHideEvent;

struct PlaylistTabData {
    QString id;
    bool isDefaultAlbum = false;
    QString name;
    QString audioDevice = "auto";
    QStringList files;
    QStringList folders;
    bool explorerMode = false;
    QString explorerPath;
    int selectedIndex = -1;
};

class PlaylistWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit PlaylistWindow(QWidget* parent = nullptr);
    QVector<PlaylistTabData> tabs();
    int currentTabIndex() const;
    QString adjacentMediaPath(bool next) const;
    QString adjacentMediaPath(bool next, const QString& referencePath) const;
    void setCurrentPlaybackPath(const QString& path);
    void scrollCurrentPage(bool down);
    QString currentAudioDevice() const;
    void setAudioDevices(const QVector<QPair<QString, QString>>& devices);
    void addFiles(const QStringList& files, int targetTab = -1, int insertRow = -1);
    int addFilesToDefaultAlbum(const QStringList& files);
    int defaultAlbumIndex() const;
    void selectPath(const QString& path);
    void addFolder(const QString& folder, int targetTab = -1);
    void restoreTabs(const QVector<PlaylistTabData>& tabs, int selectedIndex);
    void setCurrentAudioDevice(const QString& id);
    void deleteSelectedItems();
    void moveSelectedItemsToTrash();
    void movePathToTrash(const QString& path);
    static bool isSupportedMediaPath(const QString& path);
signals:
    void playRequested(const QString& path);
    void previousFileRequested();
    void nextFileRequested();
    void audioDeviceRequested(const QString& id);
    void currentTabChanged(int index);
    void itemsRemoved(const QStringList& paths, const QString& nextPath);
    void pathsAboutToBePermanentlyDeleted(const QStringList& paths);
    void zOrderMaintenanceRequested();
    void windowActivatedByUser();
    void visibilityChanged(bool visible);
protected:
    void moveEvent(QMoveEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
private slots:
    void addTab();
    void renameCurrentTab();
    void removeCurrentTab();
    void onTabChanged(int index);
    void onTabMoved(int from, int to);
    void onAudioDeviceChanged(int index);
    void onItemActivated(QListWidgetItem* item);
private:
    QWidget* createPage(int index);
    void syncTabFromPage(int index);
    void rebuildPage(int index);
    QStringList pathsFromMime(const QMimeData* mime) const;
    void snapToScreenEdges();
    void movePathsToTrash(const QStringList& paths);
    void revealInExplorer(const QString& path);
    void scanExplorerFolder(const QString& albumId, const QString& path);
    void populateExplorerList(int tabIndex, const QFileInfoList& entries);
    void navigateExplorerItem(QListWidgetItem* item);
    PlayerTabs* tabWidget_ = nullptr;
    QComboBox* audioDeviceBox_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QVector<PlaylistTabData> tabs_;
    QVector<QListWidget*> lists_;
    QString currentPlaybackPath_;
    QVector<QPair<QString, QString>> audioDevices_;
    bool audioDevicesReady_ = false;
    bool updating_ = false;
    bool snapping_ = false;
    QHash<QString, quint64> explorerScanGeneration_;
    QHash<QString, QString> explorerScanPendingPath_;
    QHash<QString, quint64> explorerScanPendingGeneration_;
    QHash<QString, QFileInfoList> explorerFolderCache_;
};
