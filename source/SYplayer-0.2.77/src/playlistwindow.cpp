#include "playlistwindow.h"
#include <QTabWidget>
#include <QTabBar>
#include <QListWidget>
#include <QComboBox>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QAbstractItemView>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QCheckBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QDirIterator>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QPainter>
#include <QDropEvent>
#include <QKeyEvent>
#include <QShowEvent>
#include <QHideEvent>
#include <QResizeEvent>
#include <QFocusEvent>
#include <QEvent>
#include <QDir>
#include <QUrl>
#include <QHeaderView>
#include <QMoveEvent>
#include <QMenu>
#include <QAction>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QWheelEvent>
#include <QClipboard>
#include <QDesktopServices>
#include <QUuid>
#include <QGuiApplication>
#include <QScreen>
#include <QCloseEvent>
#include <QMouseEvent>
#include <QWindow>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileIconProvider>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <string>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shldisp.h>
#include <oleauto.h>
#endif

class PlayerTabs final : public QTabWidget {
public:
    using QTabWidget::QTabWidget;
    QTabBar* exposedTabBar() const { return tabBar(); }
};

class PlaylistHeader final : public QWidget {
public:
    using QWidget::QWidget;
protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && window() && window()->windowHandle() && window()->windowHandle()->startSystemMove()) {
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }
};

class PlaylistListWidget final : public QListWidget {
    Q_OBJECT
public:
    using QListWidget::QListWidget;
signals:
    void filesDropped(const QStringList& paths, int insertRow);
    void deleteRequested();
    void deleteToTrashRequested();
    void itemsReordered();
    void refreshRequested();
    void wheelScrolled();
    void previousRequested();
    void nextRequested();
protected:
    void wheelEvent(QWheelEvent* e) override {
        QListWidget::wheelEvent(e);
        emit wheelScrolled();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Delete && e->modifiers().testFlag(Qt::ShiftModifier) && !selectedItems().isEmpty()) {
            emit deleteToTrashRequested();
            e->accept();
            return;
        }
        if (e->key() == Qt::Key_Delete && !selectedItems().isEmpty()) {
            emit deleteRequested();
            e->accept();
            return;
        }
        if (e->key() == Qt::Key_F5) {
            emit refreshRequested();
            e->accept();
            return;
        }
        if (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown) {
            if (e->key() == Qt::Key_PageUp) emit previousRequested();
            else emit nextRequested();
            e->accept();
            return;
        }
        QListWidget::keyPressEvent(e);
    }
    void dragEnterEvent(QDragEnterEvent* e) override {
        if (e->mimeData()->hasUrls()) {
            externalDragActive_ = true;
            updateDropIndicator(e->position().toPoint());
            e->setDropAction(Qt::CopyAction);
            e->accept();
            return;
        }
        clearDropIndicator();
        QListWidget::dragEnterEvent(e);
    }
    void dragMoveEvent(QDragMoveEvent* e) override {
        if (e->mimeData()->hasUrls()) {
            externalDragActive_ = true;
            updateDropIndicator(e->position().toPoint());
            e->setDropAction(Qt::CopyAction);
            e->accept();
            return;
        }
        clearDropIndicator();
        QListWidget::dragMoveEvent(e);
    }
    void dragLeaveEvent(QDragLeaveEvent* e) override {
        clearDropIndicator();
        QListWidget::dragLeaveEvent(e);
    }
    void dropEvent(QDropEvent* e) override {
        if (e->mimeData()->hasUrls()) {
            const int insertRow = insertionRowAt(e->position().toPoint(), nullptr);
            QStringList paths;
            for (const auto& u : e->mimeData()->urls()) {
                if (!u.isLocalFile() && u.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) != 0) continue;
                QString path = u.toLocalFile();
                if (path.isEmpty()) continue;
                path = QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(path)));
                paths << path;
            }
            clearDropIndicator();
            emit filesDropped(paths, insertRow);
            e->setDropAction(Qt::CopyAction);
            e->accept();
            return;
        }
        clearDropIndicator();
        QListWidget::dropEvent(e);
        emit itemsReordered();
    }
    void paintEvent(QPaintEvent* e) override {
        QListWidget::paintEvent(e);
        if (!externalDragActive_ || dropIndicatorY_ < 0 || !viewport()) return;
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(QPen(QColor(112, 184, 255), 2));
        const int y = qBound(1, dropIndicatorY_, qMax(1, viewport()->height() - 2));
        painter.drawLine(4, y, qMax(4, viewport()->width() - 5), y);
    }
private:
    int insertionRowAt(const QPoint& position, int* indicatorY) const {
        if (QListWidgetItem* targetItem = itemAt(position)) {
            const QRect targetRect = visualItemRect(targetItem);
            const bool insertAfter = position.y() >= targetRect.center().y();
            if (indicatorY) *indicatorY = insertAfter ? targetRect.bottom() : targetRect.top();
            return row(targetItem) + (insertAfter ? 1 : 0);
        }
        if (count() == 0) {
            if (indicatorY) *indicatorY = 2;
            return 0;
        }
        const QRect firstRect = visualItemRect(item(0));
        const QRect lastRect = visualItemRect(item(count() - 1));
        if (position.y() < firstRect.top()) {
            if (indicatorY) *indicatorY = firstRect.top();
            return 0;
        }
        if (indicatorY) *indicatorY = lastRect.bottom();
        return count();
    }
    void updateDropIndicator(const QPoint& position) {
        int indicatorY = -1;
        const int insertRow = insertionRowAt(position, &indicatorY);
        if (dropInsertRow_ == insertRow && dropIndicatorY_ == indicatorY && externalDragActive_) return;
        dropInsertRow_ = insertRow;
        dropIndicatorY_ = indicatorY;
        externalDragActive_ = true;
        viewport()->update();
    }
    void clearDropIndicator() {
        if (!externalDragActive_ && dropIndicatorY_ < 0 && dropInsertRow_ < 0) return;
        externalDragActive_ = false;
        dropInsertRow_ = -1;
        dropIndicatorY_ = -1;
        viewport()->update();
    }
    bool externalDragActive_ = false;
    int dropInsertRow_ = -1;
    int dropIndicatorY_ = -1;
};

class FullAudioDevicePopupStyle final : public QProxyStyle {
public:
    explicit FullAudioDevicePopupStyle(QStyle* baseStyle) : QProxyStyle(baseStyle) {}
    int styleHint(StyleHint hint, const QStyleOption* option = nullptr,
                  const QWidget* widget = nullptr,
                  QStyleHintReturn* returnData = nullptr) const override {
        if (hint == QStyle::SH_ComboBox_Popup) return 0;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
};

static const char* kDarkStyle = R"(
QMainWindow,QWidget { background:#202020; color:#e8e8e8; }
QTabWidget::pane { border:1px solid #383838; }
QTabBar::tab { background:#292929; color:#cfcfcf; min-width:39px; padding:5px 12px; border:1px solid #3a3a3a; }
QTabBar::tab:selected { background:#3a3a3a; color:#ffffff; }
QListWidget { background:#303030; border:0; outline:0; alternate-background-color:#353535; }
QListWidget::item { color:#cfcfcf; padding:1px 6px; border-bottom:1px solid #3a3a3a; }
QListWidget::item:selected { background:#4b4b4b; color:#ffffff; }
QListWidget QScrollBar:vertical { background:#0A0A0A; width:10px; margin:0px; border:0px; }
QListWidget QScrollBar::handle:vertical { background:#333333; border:1px solid #161618; min-height:22px; }
QListWidget QScrollBar::handle:vertical:hover { background:#333333; }
QListWidget QScrollBar::add-line:vertical,QListWidget QScrollBar::sub-line:vertical { height:0px; border:0px; background:#333333; }
QListWidget QScrollBar::add-page:vertical,QListWidget QScrollBar::sub-page:vertical { background:#0A0A0A; }
QComboBox,QPushButton,QToolButton { background:#303030; border:1px solid #505050; padding:5px 8px; color:#e8e8e8; }
QComboBox QAbstractItemView { background:#303030; selection-background-color:#555555; }
QPushButton:hover,QToolButton:hover { background:#454545; }
QLabel { color:#d8d8d8; }
)";

PlaylistWindow::PlaylistWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setWindowTitle("SYplayer - 재생목록"); setMinimumSize(270, 360); resize(300, 760);
    setAcceptDrops(true); setStyleSheet(kDarkStyle);
    auto* root = new QWidget(this); auto* layout = new QVBoxLayout(root); layout->setContentsMargins(5,4,5,4); layout->setSpacing(4);
    auto* headerWidget = new PlaylistHeader(root);
    headerWidget->setCursor(Qt::ArrowCursor);
    headerWidget->setFixedHeight(27);
    auto* header = new QHBoxLayout(headerWidget); header->setContentsMargins(4,1,4,1); header->setSpacing(4);
    auto* title = new QLabel("SYplayer · 재생목록", headerWidget); title->setStyleSheet("font-weight:600;font-size:12px;");
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* add = new QPushButton("+ 앨범", headerWidget); add->setFixedSize(64,22); add->setStyleSheet("padding:0px 5px;font-size:11px;");
    auto* close = new QPushButton("×", headerWidget); close->setFixedSize(26,22); close->setStyleSheet("padding:0px;font-size:12px;"); close->setToolTip("재생목록 창 숨기기");
    header->addWidget(title); header->addStretch(); header->addWidget(add); header->addWidget(close); layout->addWidget(headerWidget);
    connect(close,&QPushButton::clicked,this,&QWidget::hide);
    tabWidget_ = new PlayerTabs(root); tabWidget_->setMovable(true); tabWidget_->setTabsClosable(false); layout->addWidget(tabWidget_,1);
    auto* audioRow = new QHBoxLayout; audioRow->setContentsMargins(0,0,0,0); audioRow->setSpacing(5);
    auto* outputLabel = new QLabel("출력",root); outputLabel->setFixedHeight(22); audioRow->addWidget(outputLabel);
    audioDeviceBox_ = new QComboBox(root);
    auto* popupStyle = new FullAudioDevicePopupStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    popupStyle->setParent(audioDeviceBox_);
    audioDeviceBox_->setStyle(popupStyle);
    audioDeviceBox_->setMinimumWidth(120);
    audioDeviceBox_->setFixedHeight(23);
    audioDeviceBox_->setMaxVisibleItems(64);
    audioDeviceBox_->setStyleSheet(
        "QComboBox { padding:0px 5px; font-size:11px; }"
        "QComboBox::drop-down { border:0px; }"
        "QComboBox QAbstractItemView { background:#303030; border:0px; outline:0px; selection-background-color:#555555; }"
        "QComboBox QAbstractItemView::item { border:0px; }");
    audioDeviceBox_->view()->setFrameShape(QFrame::NoFrame);
    audioDeviceBox_->view()->setLineWidth(0);
    audioDeviceBox_->view()->setMidLineWidth(0);
    audioDeviceBox_->view()->setStyleSheet(
        "QAbstractItemView { background:#303030; border:0px; outline:0px; }"
        "QAbstractItemView::item { border:0px; }");
    audioDeviceBox_->view()->window()->setStyleSheet("QFrame { background:#303030; border:0px; }");
    audioDeviceBox_->setToolTip("선택한 출력 장치는 다음 파일 재생을 시작할 때 적용됩니다.");
    audioRow->addWidget(audioDeviceBox_,1);
    layout->addLayout(audioRow);
    auto* actions = new QHBoxLayout; actions->setContentsMargins(0,0,0,0); actions->setSpacing(4);
    auto* addFilesButton = new QPushButton("추가",root); auto* folderButton = new QPushButton("폴더",root); auto* renameButton = new QPushButton("이름",root); auto* removeButton = new QPushButton("삭제",root);
    for (auto* button : {addFilesButton, folderButton, renameButton, removeButton}) {
        button->setFixedHeight(23);
        button->setStyleSheet("padding:0px 5px;font-size:11px;");
    }
    actions->addWidget(addFilesButton); actions->addWidget(folderButton); actions->addWidget(renameButton); actions->addWidget(removeButton); layout->addLayout(actions);
    statusLabel_ = new QLabel("0개 항목",root); statusLabel_->setStyleSheet("color:#a9a9a9;font-size:11px;padding-left:1em;"); layout->addWidget(statusLabel_);
    setCentralWidget(root);
    connect(add,&QPushButton::clicked,this,&PlaylistWindow::addTab);
    connect(addFilesButton,&QPushButton::clicked,this,[this]{ const auto files=QFileDialog::getOpenFileNames(this,"미디어 파일 추가"); addFiles(files); });
    connect(folderButton,&QPushButton::clicked,this,[this]{ const auto dir=QFileDialog::getExistingDirectory(this,"폴더 추가"); if(!dir.isEmpty()) addFolder(dir); });
    connect(renameButton,&QPushButton::clicked,this,&PlaylistWindow::renameCurrentTab);
    connect(removeButton,&QPushButton::clicked,this,&PlaylistWindow::removeCurrentTab);
    connect(tabWidget_,&QTabWidget::currentChanged,this,&PlaylistWindow::onTabChanged);
    connect(tabWidget_->exposedTabBar(),&QTabBar::tabMoved,this,&PlaylistWindow::onTabMoved);
    connect(tabWidget_->exposedTabBar(),&QTabBar::tabBarDoubleClicked,this,[this](int i){ if(i>=0){tabWidget_->setCurrentIndex(i);renameCurrentTab();} });
    connect(audioDeviceBox_,qOverload<int>(&QComboBox::currentIndexChanged),this,&PlaylistWindow::onAudioDeviceChanged);
    PlaylistTabData defaultTab;
    defaultTab.id = QStringLiteral("syplayer.default.album.v1");
    defaultTab.isDefaultAlbum = true;
    defaultTab.name = QStringLiteral("기본");
    tabs_.push_back(defaultTab);
    tabWidget_->addTab(createPage(0), tabs_[0].name);
}

QVector<PlaylistTabData> PlaylistWindow::tabs(){for(int i=0;i<tabs_.size();++i)syncTabFromPage(i);return tabs_;}
int PlaylistWindow::defaultAlbumIndex() const {
    for (int i = 0; i < tabs_.size(); ++i)
        if (tabs_[i].isDefaultAlbum && tabs_[i].id == QStringLiteral("syplayer.default.album.v1")) return i;
    return -1;
}
int PlaylistWindow::addFilesToDefaultAlbum(const QStringList& files) {
    const int target = defaultAlbumIndex();
    if (target < 0 || target >= tabs_.size()) return -1;
    syncTabFromPage(target);
    int added = 0;
    for (const QString& path : files) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile() || !info.isReadable()) continue;
        const QString absolute = info.absoluteFilePath();
        if (!tabs_[target].files.contains(absolute, Qt::CaseInsensitive)) {
            tabs_[target].files.push_back(absolute);
            ++added;
        }
    }
    if (added > 0 && tabs_[target].selectedIndex < 0) tabs_[target].selectedIndex = 0;
    rebuildPage(target);
    const int activeTab = currentTabIndex();
    if (activeTab >= 0 && activeTab < tabs_.size()) {
        if (tabs_[activeTab].explorerMode)
            statusLabel_->setText(QStringLiteral("탐색기 · %1").arg(tabs_[activeTab].explorerPath));
        else
            statusLabel_->setText(QString("%1개 항목").arg(lists_[activeTab]->count()));
    }
    return added;
}
int PlaylistWindow::currentTabIndex() const { return tabWidget_->currentIndex(); }
void PlaylistWindow::scrollCurrentPage(bool down) {
    const int index = currentTabIndex();
    if (index < 0 || index >= lists_.size() || !lists_[index]) return;
    QScrollBar* bar = lists_[index]->verticalScrollBar();
    const int step = qMax(1, bar->pageStep());
    bar->setValue(bar->value() + (down ? step : -step));
}
QString PlaylistWindow::adjacentMediaPath(bool next) const {
    return adjacentMediaPath(next, QString());
}

QString PlaylistWindow::adjacentMediaPath(bool next, const QString& referencePath) const {
    const int activeTab = currentTabIndex();
    const int delta = next ? 1 : -1;

    auto findAdjacentInTab = [&](int tab, bool useCurrentRow, bool* referenceFound) -> QString {
        if (referenceFound) *referenceFound = false;
        if (tab < 0 || tab >= lists_.size() || tab >= tabs_.size() || !lists_[tab]) return {};
        const QListWidget* list = lists_[tab];
        int anchorRow = useCurrentRow ? list->currentRow() : -1;
        if (!useCurrentRow && !referencePath.isEmpty()) {
            for (int row = 0; row < list->count(); ++row) {
                const QListWidgetItem* item = list->item(row);
                if (item && item->data(Qt::UserRole).toString().compare(referencePath, Qt::CaseInsensitive) == 0) {
                    anchorRow = row;
                    break;
                }
            }
        }
        if (anchorRow < 0) return {};
        if (referenceFound) *referenceFound = true;
        for (int row = anchorRow + delta; row >= 0 && row < list->count(); row += delta) {
            const QListWidgetItem* item = list->item(row);
            if (!item || item->data(Qt::UserRole + 1).toString() != QStringLiteral("file")) continue;
            const QString path = item->data(Qt::UserRole).toString();
            if (path.isEmpty()) continue;
            if (tabs_[tab].explorerMode && !isSupportedMediaPath(path)) continue;
            return path;
        }
        return {};
    };

    bool referenceFound = false;
    if (referencePath.isEmpty())
        return findAdjacentInTab(activeTab, true, &referenceFound);

    // Prefer the visible album, but keep navigation attached to the album that
    // actually owns the current file if the user switched tabs during playback.
    QString adjacent = findAdjacentInTab(activeTab, false, &referenceFound);
    if (referenceFound) return adjacent; // A final item must not fall through to another album.
    for (int tab = 0; tab < lists_.size(); ++tab) {
        if (tab == activeTab) continue;
        adjacent = findAdjacentInTab(tab, false, &referenceFound);
        if (referenceFound) return adjacent;
    }
    return {};
}

void PlaylistWindow::setCurrentPlaybackPath(const QString& path) {
    currentPlaybackPath_ = path;
}
QString PlaylistWindow::currentAudioDevice() const { const int i=currentTabIndex(); return i>=0&&i<tabs_.size()?tabs_[i].audioDevice:QStringLiteral("auto"); }
QWidget* PlaylistWindow::createPage(int index) {
    auto* page=new QWidget; auto* layout=new QVBoxLayout(page); layout->setContentsMargins(0,0,0,0);
    auto* list=new PlaylistListWidget(page); list->setAlternatingRowColors(true); list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); list->setTextElideMode(Qt::ElideRight);
// 13px × 1.04 = 13.52px; round to the nearest whole-pixel icon size.
    // QListWidget derives each row's height from this icon size, preserving the
    // existing 1px vertical padding and 6px horizontal padding.
    list->setIconSize(QSize(14, 14));
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setDragEnabled(true); list->setAcceptDrops(true); list->setDropIndicatorShown(true); list->setDefaultDropAction(Qt::MoveAction); list->setDragDropMode(QAbstractItemView::DragDrop);
    lists_.insert(index,list); layout->addWidget(list);
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::previousRequested,
            this, &PlaylistWindow::previousFileRequested);
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::nextRequested,
            this, &PlaylistWindow::nextFileRequested);
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::wheelScrolled, this, [this] {
        if (!isVisible()) return;
        activateWindow();
        raise();
        emit windowActivatedByUser();
    });
    connect(list,&QListWidget::itemDoubleClicked,this,&PlaylistWindow::onItemActivated);
    QWidget* pageIdentity=page;
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::itemsReordered, this,
            [this, pageIdentity] {
                const int target = tabWidget_->indexOf(pageIdentity);
                if (target >= 0) { syncTabFromPage(target); rebuildPage(target); }
            });
    connect(list, &QWidget::customContextMenuRequested, this,
            [this, list](const QPoint& pos) {
                const QPoint viewportPos = list->viewport()->mapFrom(list, pos);
                QListWidgetItem* item = list->itemAt(viewportPos);
                if (!item) return;
                if (!item->isSelected()) {
                    list->clearSelection();
                    item->setSelected(true);
                    list->setCurrentItem(item);
                }
                const QString path = item->data(Qt::UserRole).toString();
                if (path.isEmpty()) return;
                QMenu menu(this);
                QAction* copyFilename = menu.addAction(QStringLiteral("파일명 복사"));
                QAction* reveal = menu.addAction(QStringLiteral("바로 가기"));
                QAction* chosen = menu.exec(list->mapToGlobal(pos));
                if (chosen == copyFilename)
                    QGuiApplication::clipboard()->setText(QFileInfo(path).fileName());
                else if (chosen == reveal)
                    revealInExplorer(path);
            });
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::filesDropped, this,
            [this, pageIdentity](const QStringList& paths, int insertRow) {
                const int target = tabWidget_->indexOf(pageIdentity);
                if (target < 0) return;
                QStringList files;
                for (const auto& p : paths) {
                    const QFileInfo fi(p);
                    if (fi.isDir()) addFolder(fi.absoluteFilePath(), target);
                    else if (fi.isFile() && isSupportedMediaPath(p)) files << fi.absoluteFilePath();
                }
                addFiles(files, target, insertRow);
            });
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::deleteRequested,
            this, &PlaylistWindow::deleteSelectedItems);
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::deleteToTrashRequested,
            this, &PlaylistWindow::moveSelectedItemsToTrash);
    connect(static_cast<PlaylistListWidget*>(list), &PlaylistListWidget::refreshRequested,
            this, [this, pageIdentity] {
                const int target = tabWidget_->indexOf(pageIdentity);
                if (target < 0 || target >= tabs_.size() || !tabs_[target].explorerMode) return;
                const QString cacheKey = QDir::cleanPath(QDir::fromNativeSeparators(tabs_[target].explorerPath)).toCaseFolded();
                explorerFolderCache_.remove(cacheKey);
                explorerScanPendingPath_.remove(tabs_[target].id);
                explorerScanPendingGeneration_.remove(tabs_[target].id);
                rebuildPage(target);
            });
    connect(list,&QListWidget::itemSelectionChanged,this,[this,pageIdentity,list]{const int current=tabWidget_->indexOf(pageIdentity);if(current>=0&&current<tabs_.size()){tabs_[current].selectedIndex=list->currentRow();statusLabel_->setText(QString("%1개 항목").arg(list->count()));}});
    return page;
}
void PlaylistWindow::syncTabFromPage(int index) {
    if(index<0||index>=tabs_.size()||index>=lists_.size())return;
    auto* list=lists_[index];
    tabs_[index].selectedIndex=list->currentRow();
    if (tabs_[index].explorerMode) return;
    QStringList paths; for(int i=0;i<list->count();++i) paths<<list->item(i)->data(Qt::UserRole).toString();
    tabs_[index].files=paths;
}
void PlaylistWindow::rebuildPage(int index) {
    if(index<0||index>=tabs_.size()||index>=lists_.size())return;
    auto* list=lists_[index];
    QSignalBlocker blocker(list);
    list->clear();
    if (tabs_[index].explorerMode) {
        const QString path = tabs_[index].explorerPath;
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            statusLabel_->setText(QStringLiteral("폴더를 찾을 수 없습니다"));
            return;
        }
        QDir current(path);
        const QString currentAbsolute = QDir::cleanPath(current.absolutePath());
        if (current.cdUp()) {
            const QString parentPath = QDir::cleanPath(current.absolutePath());
            if (parentPath.compare(currentAbsolute, Qt::CaseInsensitive) != 0) {
                auto* parentItem = new QListWidgetItem(QStringLiteral("%1. ..").arg(list->count() + 1, 3, 10, QChar('0')));
                parentItem->setIcon(QFileIconProvider().icon(QFileIconProvider::Folder));
                parentItem->setData(Qt::UserRole, parentPath);
                parentItem->setData(Qt::UserRole + 1, QStringLiteral("directory"));
                parentItem->setToolTip(parentPath);
                list->addItem(parentItem);
            }
        }
        statusLabel_->setText(QStringLiteral("폴더 내용 읽는 중…"));
        scanExplorerFolder(tabs_[index].id, currentAbsolute);
        return;
    }
    QFileIconProvider fileIcons;
    for(int row=0; row<tabs_[index].files.size(); ++row) {
        const QString& path = tabs_[index].files[row];
        const QFileInfo info(path);
        const QString label = QStringLiteral("%1. %2").arg(row + 1, 3, 10, QChar('0')).arg(info.fileName());
        auto* item = new QListWidgetItem(fileIcons.icon(info), label);
        item->setToolTip(path);
        item->setData(Qt::UserRole,path);
        item->setData(Qt::UserRole + 1, QStringLiteral("file"));
        list->addItem(item);
    }
    if(tabs_[index].selectedIndex>=0&&tabs_[index].selectedIndex<list->count())list->setCurrentRow(tabs_[index].selectedIndex);
}

void PlaylistWindow::populateExplorerList(int tabIndex, const QFileInfoList& entries) {
    if (tabIndex < 0 || tabIndex >= lists_.size() || tabIndex >= tabs_.size()) return;
    auto* list = lists_[tabIndex];
    QSignalBlocker blocker(list);
    // Preserve the parent item, if present; it is part of the same numbering sequence.
    int row = list->count();
    QFileIconProvider icons;
    for (const QFileInfo& info : entries) {
        if (!info.isDir() && !isSupportedMediaPath(info.absoluteFilePath())) continue;
        const QString label = QStringLiteral("%1. %2").arg(row + 1, 3, 10, QChar('0')).arg(info.fileName());
        auto* item = new QListWidgetItem(icons.icon(info), label);
        item->setToolTip(info.absoluteFilePath());
        item->setData(Qt::UserRole, info.absoluteFilePath());
        item->setData(Qt::UserRole + 1, info.isDir() ? QStringLiteral("directory") : QStringLiteral("file"));
        list->addItem(item);
        ++row;
    }
    tabs_[tabIndex].selectedIndex = -1;
    if (tabIndex == currentTabIndex())
        statusLabel_->setText(QStringLiteral("%1개 항목").arg(list->count()));
}

void PlaylistWindow::scanExplorerFolder(const QString& albumId, const QString& path) {
    const QString cacheKey = QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded();
    int tabIndex = -1;
    for (int i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].id == albumId) { tabIndex = i; break; }
    }
    if (tabIndex < 0) return;

    if (explorerFolderCache_.contains(cacheKey)) {
        ++explorerScanGeneration_[albumId];
        explorerScanPendingPath_.remove(albumId);
        explorerScanPendingGeneration_.remove(albumId);
        populateExplorerList(tabIndex, explorerFolderCache_.value(cacheKey));
        return;
    }
    // An empty directory can legitimately leave the list empty. Avoid starting
    // a second worker for the same folder while the first one is still running.
    if (explorerScanPendingPath_.value(albumId) == cacheKey &&
        explorerScanPendingGeneration_.value(albumId) == explorerScanGeneration_.value(albumId)) return;

    const quint64 generation = explorerScanGeneration_.value(albumId) + 1;
    explorerScanGeneration_.insert(albumId, generation);
    explorerScanPendingPath_.insert(albumId, cacheKey);
    explorerScanPendingGeneration_.insert(albumId, generation);

    auto* watcher = new QFutureWatcher<QFileInfoList>(this);
    connect(watcher, &QFutureWatcher<QFileInfoList>::finished, this, [this, watcher, albumId, path, cacheKey, generation]() {
        const QFileInfoList entries = watcher->result();
        watcher->deleteLater();
        if (explorerScanPendingGeneration_.value(albumId) == generation) {
            explorerScanPendingPath_.remove(albumId);
            explorerScanPendingGeneration_.remove(albumId);
        }
        if (explorerScanGeneration_.value(albumId) != generation) return;

        int currentTab = -1;
        for (int i = 0; i < tabs_.size(); ++i) {
            if (tabs_[i].id == albumId) { currentTab = i; break; }
        }
        if (currentTab < 0 || currentTab >= lists_.size() || !tabs_[currentTab].explorerMode) return;
        explorerFolderCache_.insert(cacheKey, entries);
        if (QDir::cleanPath(QDir::fromNativeSeparators(tabs_[currentTab].explorerPath)).compare(
                QDir::cleanPath(QDir::fromNativeSeparators(path)), Qt::CaseInsensitive) != 0) return;
        populateExplorerList(currentTab, entries);
    });
    watcher->setFuture(QtConcurrent::run([path]() {
        QDir dir(path);
        return dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Readable,
                                 QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    }));
}

void PlaylistWindow::addTab(){
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("새 앨범"));
    auto* root = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout;
    auto* nameEdit = new QLineEdit(QStringLiteral("새 앨범 %1").arg(tabs_.size() + 1), &dialog);
    auto* explorerCheck = new QCheckBox(QStringLiteral("탐색기 형식으로"), &dialog);
    row->addWidget(nameEdit, 1);
    row->addWidget(explorerCheck, 0, Qt::AlignRight);
    root->addLayout(row);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString name = nameEdit->text().trimmed();
    if (name.isEmpty()) return;

    QString initialFolder;
    const bool explorerMode = explorerCheck->isChecked();
    if (explorerMode) {
        initialFolder = QFileDialog::getExistingDirectory(this, QStringLiteral("탐색할 드라이브 또는 폴더 선택"), QDir::homePath(), QFileDialog::ShowDirsOnly);
        if (initialFolder.isEmpty()) return;
    }

    const int index = tabs_.size();
    PlaylistTabData tab;
    tab.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    tab.name = name;
    tab.explorerMode = explorerMode;
    tab.explorerPath = initialFolder;
    tabs_.push_back(tab);
    updating_ = true;
    tabWidget_->addTab(createPage(index), tab.name);
    tabWidget_->setCurrentIndex(index);
    updating_ = false;
    if (explorerMode) rebuildPage(index);
    onTabChanged(index);
}
void PlaylistWindow::renameCurrentTab(){const int i=currentTabIndex();if(i<0)return;bool ok=false;const QString name=QInputDialog::getText(this,"탭 이름 변경","새 탭 이름:",QLineEdit::Normal,tabs_[i].name,&ok);if(ok&&!name.trimmed().isEmpty()){tabs_[i].name=name.trimmed();tabWidget_->setTabText(i,name.trimmed());}}
void PlaylistWindow::removeCurrentTab(){
    const int i = currentTabIndex();
    if (i < 0 || i >= tabs_.size()) return;
    if (tabs_[i].isDefaultAlbum) {
        tabs_[i].files.clear();
        tabs_[i].folders.clear();
        tabs_[i].selectedIndex = -1;
        rebuildPage(i);
        statusLabel_->setText(QStringLiteral("기본 앨범의 내용을 비웠습니다"));
        return;
    }
    if (tabs_.size() == 1) return;
    syncTabFromPage(i);
    updating_ = true;
    tabs_.removeAt(i);
    auto* page = tabWidget_->widget(i);
    tabWidget_->removeTab(i);
    page->deleteLater();
    lists_.removeAt(i);
    updating_ = false;
    onTabChanged(currentTabIndex());
}
void PlaylistWindow::onTabMoved(int from,int to){if(from<0||to<0||from>=tabs_.size()||to>=tabs_.size())return;tabs_.move(from,to);lists_.move(from,to);onTabChanged(tabWidget_->currentIndex());}
void PlaylistWindow::onTabChanged(int index){
    if(updating_||index<0||index>=tabs_.size())return;
    syncTabFromPage(index);
    updating_=true;
    audioDeviceBox_->clear();
    for(const auto& d:audioDevices_)audioDeviceBox_->addItem(d.second,d.first);
    int found=audioDeviceBox_->findData(tabs_[index].audioDevice);
    if(found<0){found=0;if(audioDevicesReady_)tabs_[index].audioDevice="auto";}
    audioDeviceBox_->setCurrentIndex(found);
    audioDeviceBox_->setMaxVisibleItems(qMax(1, audioDeviceBox_->count()));
    updating_=false;
    if (tabs_[index].explorerMode) {
        statusLabel_->setText(QStringLiteral("탐색기 · %1").arg(tabs_[index].explorerPath));
        if (lists_[index]->count() == 0) rebuildPage(index);
    } else {
        statusLabel_->setText(QString("%1개 항목").arg(tabs_[index].files.size()));
    }
    emit currentTabChanged(index);
}
void PlaylistWindow::onAudioDeviceChanged(int index){if(updating_||index<0)return;const int tab=currentTabIndex();if(tab<0||tab>=tabs_.size())return;const QString id=audioDeviceBox_->itemData(index).toString();tabs_[tab].audioDevice=id;emit audioDeviceRequested(id);}
void PlaylistWindow::onItemActivated(QListWidgetItem* item){
    if (!item) return;
    const int tab = currentTabIndex();
    if (tab >= 0 && tab < tabs_.size() && tabs_[tab].explorerMode) {
        const QString path = item->data(Qt::UserRole).toString();
        const QString kind = item->data(Qt::UserRole + 1).toString();
        if (kind == QStringLiteral("directory") && QFileInfo(path).isDir()) {
            tabs_[tab].explorerPath = QFileInfo(path).absoluteFilePath();
            tabs_[tab].selectedIndex = -1;
            rebuildPage(tab);
            return;
        }
        if (kind == QStringLiteral("file") && QFileInfo(path).isFile()) {
            emit playRequested(path);
            return;
        }
    }
    emit playRequested(item->data(Qt::UserRole).toString());
}
void PlaylistWindow::setAudioDevices(const QVector<QPair<QString,QString>>& devices) {
    audioDevices_ = devices;
    if (audioDevices_.isEmpty()) audioDevices_.push_back({"auto", "자동 (Windows 기본 장치)"});
    audioDevicesReady_ = true;
    onTabChanged(currentTabIndex());
}
void PlaylistWindow::addFiles(const QStringList& files, int targetTab, int insertRow) {
    const int index = targetTab < 0 ? currentTabIndex() : targetTab;
    if (index < 0 || index >= tabs_.size()) return;
    syncTabFromPage(index);
    int insertion = insertRow < 0 ? tabs_[index].files.size()
                                  : qBound(0, insertRow, tabs_[index].files.size());
    int inserted = 0;
    for (const QString& path : files) {
        const QFileInfo info(path);
        if (!info.isFile()) continue;
        const QString absolutePath = info.absoluteFilePath();
        if (tabs_[index].files.contains(absolutePath, Qt::CaseInsensitive)) continue;
        tabs_[index].files.insert(insertion, absolutePath);
        ++insertion;
        ++inserted;
    }
    if (inserted > 0 && tabs_[index].selectedIndex >= 0 && tabs_[index].selectedIndex >= insertion - inserted)
        tabs_[index].selectedIndex += inserted;
    if (tabs_[index].selectedIndex < 0 && !tabs_[index].files.isEmpty())
        tabs_[index].selectedIndex = 0;
    rebuildPage(index);
    statusLabel_->setText(QString("%1개 항목").arg(tabs_[index].files.size()));
}
void PlaylistWindow::selectPath(const QString& path) {
    if (path.isEmpty()) return;
    const int activeTab = currentTabIndex();
    auto selectInTab = [&](int tab) -> bool {
        if (tab < 0 || tab >= tabs_.size() || tab >= lists_.size() || !lists_[tab]) return false;
        QListWidget* list = lists_[tab];
        for (int row = 0; row < list->count(); ++row) {
            QListWidgetItem* item = list->item(row);
            if (item && item->data(Qt::UserRole).toString().compare(path, Qt::CaseInsensitive) == 0) {
                if (tabWidget_->currentIndex() != tab) tabWidget_->setCurrentIndex(tab);
                lists_[tab]->setCurrentRow(row);
                tabs_[tab].selectedIndex = row;
                return true;
            }
        }
        return false;
    };
    if (selectInTab(activeTab)) return;
    for (int tab = 0; tab < tabs_.size(); ++tab) {
        if (tab != activeTab && selectInTab(tab)) return;
    }
}
void PlaylistWindow::addFolder(const QString& folder, int targetTab) {
    const int target = targetTab < 0 ? currentTabIndex() : targetTab;
    // Folder import is intentionally limited to files directly inside the
    // selected folder. Nested folders are imported separately.
    QDirIterator it(folder, QDir::Files, QDirIterator::NoIteratorFlags);
    QStringList found;
    static const QStringList media = {
        "3g2","3gp","aac","aiff","alac","ape","avi","flac","flv","m2ts",
        "m4a","m4v","mkv","mov","mp3","mp4","mpeg","mpg","mts","mxf",
        "ogg","ogm","ogv","opus","ts","vob","wav","webm","wma","wmv"
    };
    while (it.hasNext()) {
        const QString path = it.next();
        if (media.contains(QFileInfo(path).suffix().toLower()))
            found << path;
    }
    if (target >= 0 && target < tabs_.size() &&
        !tabs_[target].folders.contains(folder, Qt::CaseInsensitive))
        tabs_[target].folders << folder;
    addFiles(found, target);
}
void PlaylistWindow::restoreTabs(const QVector<PlaylistTabData>& restored,int selectedIndex) {
    if (restored.isEmpty()) return;
    updating_ = true;
    while (tabWidget_->count()) {
        auto* page = tabWidget_->widget(0);
        tabWidget_->removeTab(0);
        page->deleteLater();
    }
    tabs_.clear();
    lists_.clear();

    QVector<PlaylistTabData> normalized = restored;
    int defaultIndex = -1;
    for (int i = 0; i < normalized.size(); ++i) {
        auto& tab = normalized[i];
        if (tab.isDefaultAlbum && tab.id == QStringLiteral("syplayer.default.album.v1") && defaultIndex < 0) {
            defaultIndex = i;
        } else {
            if (tab.id.isEmpty() || tab.id == QStringLiteral("syplayer.default.album.v1"))
                tab.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (tab.isDefaultAlbum) tab.isDefaultAlbum = false;
        }
    }
    if (defaultIndex < 0) {
        PlaylistTabData defaultTab;
        defaultTab.id = QStringLiteral("syplayer.default.album.v1");
        defaultTab.isDefaultAlbum = true;
        defaultTab.name = QStringLiteral("기본");
        normalized.prepend(defaultTab);
        defaultIndex = 0;
        if (selectedIndex >= 0) ++selectedIndex;
    }
    for (int i = 0; i < normalized.size(); ++i) {
        auto& tab = normalized[i];
        if (i == defaultIndex) {
            tab.id = QStringLiteral("syplayer.default.album.v1");
            tab.isDefaultAlbum = true;
            if (tab.name.trimmed().isEmpty()) tab.name = QStringLiteral("기본");
        } else {
            tab.isDefaultAlbum = false;
            if (tab.id.isEmpty()) tab.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        tabs_.push_back(tab);
        const int index = tabs_.size() - 1;
        tabWidget_->addTab(createPage(index), tab.name);
        rebuildPage(index);
    }
    tabWidget_->setCurrentIndex(qBound(0, selectedIndex, tabs_.size() - 1));
    updating_ = false;
    onTabChanged(tabWidget_->currentIndex());
}
void PlaylistWindow::setCurrentAudioDevice(const QString& id){const int i=currentTabIndex();if(i>=0&&i<tabs_.size())tabs_[i].audioDevice=id;onTabChanged(i);}
bool PlaylistWindow::isSupportedMediaPath(const QString& path) {
    static const QStringList media = {"3g2","3gp","aac","aiff","alac","ape","avi","flac","flv","m2ts","m4a","m4v","mkv","mov","mp3","mp4","mpeg","mpg","mts","mxf","ogg","ogm","ogv","opus","ts","vob","wav","webm","wma","wmv"};
    return media.contains(QFileInfo(path).suffix().toLower());
}
QStringList PlaylistWindow::pathsFromMime(const QMimeData* mime) const {
    QStringList out;
    if (!mime || !mime->hasUrls()) return out;
    for (const auto& url : mime->urls()) {
        if (!url.isLocalFile() && url.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) != 0) continue;
        QString path = url.toLocalFile();
        if (path.isEmpty()) continue;
        path = QDir::toNativeSeparators(QDir::cleanPath(QDir::fromNativeSeparators(path)));
        out << path;
    }
    return out;
}
void PlaylistWindow::deleteSelectedItems() {
    const int tab = currentTabIndex();
    if (tab < 0 || tab >= lists_.size() || tab >= tabs_.size()) return;
    QListWidget* list = lists_[tab];
    const auto selected = list->selectedItems();
    if (selected.isEmpty()) return;

    QVector<int> rows;
    QStringList removed;
    rows.reserve(selected.size());
    for (QListWidgetItem* item : selected) {
        const int row = list->row(item);
        if (row >= 0) { rows.push_back(row); removed << item->data(Qt::UserRole).toString(); }
    }
    if (rows.isEmpty()) return;
    std::sort(rows.begin(), rows.end());
    const int nextRow = qMin(rows.first(), list->count() - rows.size());
    for (auto it = rows.crbegin(); it != rows.crend(); ++it) delete list->takeItem(*it);

    const QString nextPath = (nextRow >= 0 && nextRow < list->count())
        ? list->item(nextRow)->data(Qt::UserRole).toString() : QString();
    tabs_[tab].selectedIndex = nextRow >= 0 && nextRow < list->count() ? nextRow : -1;
    if (tabs_[tab].selectedIndex >= 0) list->setCurrentRow(tabs_[tab].selectedIndex);
    syncTabFromPage(tab);
    rebuildPage(tab);
    statusLabel_->setText(QString("%1개 항목").arg(list->count()));
    emit itemsRemoved(removed, nextPath);
}
void PlaylistWindow::moveSelectedItemsToTrash() {
    const int tab = currentTabIndex();
    if (tab < 0 || tab >= lists_.size()) return;
    QStringList paths;
    for (QListWidgetItem* item : lists_[tab]->selectedItems())
        paths << item->data(Qt::UserRole).toString();
    movePathsToTrash(paths);
}

void PlaylistWindow::movePathToTrash(const QString& path) {
    if (path.trimmed().isEmpty()) return;
    const int activeTab = currentTabIndex();
    auto selectPathInTab = [&](int tab) -> bool {
        if (tab < 0 || tab >= lists_.size() || tab >= tabs_.size() || !lists_[tab]) return false;
        for (int row = 0; row < lists_[tab]->count(); ++row) {
            QListWidgetItem* item = lists_[tab]->item(row);
            if (item && item->data(Qt::UserRole).toString().compare(path, Qt::CaseInsensitive) == 0) {
                if (tabWidget_->currentIndex() != tab) tabWidget_->setCurrentIndex(tab);
                lists_[tab]->setCurrentRow(row);
                lists_[tab]->clearSelection();
                item->setSelected(true);
                tabs_[tab].selectedIndex = row;
                return true;
            }
        }
        return false;
    };
    if (!selectPathInTab(activeTab)) {
        bool found = false;
        for (int tab = 0; tab < tabs_.size(); ++tab) {
            if (tab != activeTab && selectPathInTab(tab)) { found = true; break; }
        }
        if (!found) {
            movePathsToTrash({path});
            return;
        }
    }
    movePathsToTrash({path});
}

static bool isRemoteStoragePath(const QString& path) {
#ifdef Q_OS_WIN
    const std::wstring nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    if (nativePath.empty()) return false;
    wchar_t volumePath[MAX_PATH + 1] = {};
    if (GetVolumePathNameW(nativePath.c_str(), volumePath, MAX_PATH) &&
        GetDriveTypeW(volumePath) == DRIVE_REMOTE) return true;
    return nativePath.rfind(L"\\\\", 0) == 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}

void PlaylistWindow::movePathsToTrash(const QStringList& paths) {
    const int tab = currentTabIndex();
    if (paths.isEmpty() || tab < 0 || tab >= lists_.size() || tab >= tabs_.size()) return;
    QListWidget* list = lists_[tab];
    const QString playingPathBeforeDelete = currentPlaybackPath_;
    int playingRowBeforeDelete = -1;
    if (!playingPathBeforeDelete.isEmpty()) {
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->data(Qt::UserRole).toString().compare(playingPathBeforeDelete, Qt::CaseInsensitive) == 0) {
                playingRowBeforeDelete = row;
                break;
            }
        }
    }

    QStringList remotePaths;
    QStringList localPaths;
    for (const QString& path : paths) {
        const QString absolutePath = QFileInfo(path).absoluteFilePath();
        if (absolutePath.isEmpty() || !QFileInfo::exists(absolutePath)) continue;
        if (isRemoteStoragePath(absolutePath)) remotePaths << path;
        else localPaths << path;
    }

    if (!remotePaths.isEmpty() || !localPaths.isEmpty()) {
        QString title;
        QString message;
        if (!remotePaths.isEmpty() && !localPaths.isEmpty()) {
            title = QStringLiteral("파일 삭제 확인");
            message = QStringLiteral("선택한 %1개 파일 중 네트워크 드라이브 파일 %2개는 휴지통을 지원하지 않아 영구 삭제되고,\n"
                                     "로컬 파일 %3개는 휴지통으로 이동합니다.\n"
                                     "계속하시겠습니까?")
                          .arg(remotePaths.size() + localPaths.size())
                          .arg(remotePaths.size()).arg(localPaths.size());
        } else if (!remotePaths.isEmpty()) {
            title = QStringLiteral("네트워크 드라이브 파일 삭제");
            message = QStringLiteral("선택한 파일 중 %1개가 네트워크 드라이브에 있습니다.\n"
                                     "네트워크 드라이브는 휴지통을 지원하지 않아 영구 삭제됩니다.\n"
                                     "계속하시겠습니까?").arg(remotePaths.size());
        } else {
            title = QStringLiteral("파일 삭제 확인");
            message = QStringLiteral("선택한 %1개 파일을 휴지통으로 이동합니다.\n계속하시겠습니까?").arg(localPaths.size());
        }
        QMessageBox confirmation(QMessageBox::Question, title, message,
                                 QMessageBox::Yes | QMessageBox::No, this);
        confirmation.setDefaultButton(QMessageBox::Yes);
        confirmation.setEscapeButton(QMessageBox::No);
        if (QAbstractButton* yesButton = confirmation.button(QMessageBox::Yes))
            yesButton->setFocus(Qt::OtherFocusReason);
        if (confirmation.exec() != QMessageBox::Yes) {
            statusLabel_->setText(QStringLiteral("파일 삭제 취소 · 목록 %1개").arg(list->count()));
            return;
        }
    }

    if (!remotePaths.isEmpty()) emit pathsAboutToBePermanentlyDeleted(remotePaths);

    QVector<int> rows;
    QStringList moved;
    int trashed = 0, permanentlyDeleted = 0, failed = 0;
    for (const QString& path : paths) {
        const QString absolutePath = QFileInfo(path).absoluteFilePath();
        if (absolutePath.isEmpty() || !QFileInfo::exists(absolutePath)) { ++failed; continue; }
        const bool remote = isRemoteStoragePath(absolutePath);
        const bool deleted = remote ? QFile::remove(absolutePath) : QFile::moveToTrash(absolutePath);
        if (!deleted) { ++failed; continue; }
        if (remote) ++permanentlyDeleted; else ++trashed;
        moved << path;
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->data(Qt::UserRole).toString().compare(path, Qt::CaseInsensitive) == 0) {
                rows.push_back(row);
                break;
            }
        }
    }

    // If we stopped the current network file before deletion, still notify the
    // player when deletion failed so that it can reopen the original path.
    if (moved.isEmpty()) {
        if (!remotePaths.isEmpty())
            emit itemsRemoved({}, QString());
        if (failed) statusLabel_->setText(QString("파일 삭제 실패 %1개 · %2개 항목").arg(failed).arg(list->count()));
        return;
    }

    const bool deletingPlayingFile = !playingPathBeforeDelete.isEmpty() &&
        moved.contains(playingPathBeforeDelete, Qt::CaseInsensitive);
    QString nextPath;
    if (deletingPlayingFile && playingRowBeforeDelete >= 0) {
        // Pick the first surviving item AFTER the playing item. Do not wrap to
        // the beginning when the deleted file was the final playlist entry.
        for (int row = playingRowBeforeDelete + 1; row < list->count(); ++row) {
            const QListWidgetItem* item = list->item(row);
            if (!item || item->data(Qt::UserRole + 1).toString() != QStringLiteral("file")) continue;
            const QString candidate = item->data(Qt::UserRole).toString();
            if (!moved.contains(candidate, Qt::CaseInsensitive)) {
                nextPath = candidate;
                break;
            }
        }
    }

    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    if (!rows.isEmpty()) {
        const int defaultNextRow = qMin(rows.first(), list->count() - rows.size());
        for (auto it = rows.crbegin(); it != rows.crend(); ++it) delete list->takeItem(*it);

        int selectedRow = -1;
        if (deletingPlayingFile && !nextPath.isEmpty()) {
            for (int row = 0; row < list->count(); ++row) {
                if (list->item(row)->data(Qt::UserRole).toString().compare(nextPath, Qt::CaseInsensitive) == 0) {
                    selectedRow = row;
                    break;
                }
            }
        } else if (!deletingPlayingFile && defaultNextRow >= 0 && defaultNextRow < list->count()) {
            selectedRow = defaultNextRow;
            nextPath = list->item(selectedRow)->data(Qt::UserRole).toString();
        }
        tabs_[tab].selectedIndex = selectedRow;
        if (selectedRow >= 0) list->setCurrentRow(selectedRow);
        syncTabFromPage(tab);
        if (tabs_[tab].explorerMode) {
            const QString cacheKey = QDir::cleanPath(QDir::fromNativeSeparators(tabs_[tab].explorerPath)).toCaseFolded();
            explorerFolderCache_.remove(cacheKey);
            explorerScanPendingPath_.remove(tabs_[tab].id);
            explorerScanPendingGeneration_.remove(tabs_[tab].id);
        }
        rebuildPage(tab);
    }

    QString status = QStringLiteral("휴지통 %1개 · 네트워크 영구 삭제 %2개").arg(trashed).arg(permanentlyDeleted);
    if (failed) status += QStringLiteral(" · 실패 %1개").arg(failed);
    status += QStringLiteral(" · 목록 %1개").arg(list->count());
    statusLabel_->setText(status);
    emit itemsRemoved(moved, nextPath);
}
#ifdef Q_OS_WIN
static QString normalizedExplorerPath(QString path) {
    path = QDir::cleanPath(QDir::fromNativeSeparators(path));
    while (path.size() > 1 && path.endsWith(QLatin1Char('/')))
        path.chop(1);
    return path.toCaseFolded();
}

static bool activateExistingExplorerFolder(const QString& folderPath, const QString& fileName) {
    const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitializeCom = SUCCEEDED(initResult);
    if (FAILED(initResult) && initResult != RPC_E_CHANGED_MODE) return false;

    IShellWindows* shellWindows = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                      IID_PPV_ARGS(&shellWindows));
    bool foundExisting = false;
    if (SUCCEEDED(result) && shellWindows) {
        long windowCount = 0;
        if (SUCCEEDED(shellWindows->get_Count(&windowCount))) {
            const QString targetFolder = normalizedExplorerPath(folderPath);
            for (long i = 0; i < windowCount && !foundExisting; ++i) {
                VARIANT index;
                VariantInit(&index);
                V_VT(&index) = VT_I4;
                V_I4(&index) = i;

                IDispatch* dispatch = nullptr;
                result = shellWindows->Item(index, &dispatch);
                VariantClear(&index);
                if (FAILED(result) || !dispatch) continue;

                IWebBrowser2* browser = nullptr;
                result = dispatch->QueryInterface(IID_PPV_ARGS(&browser));
                dispatch->Release();
                if (FAILED(result) || !browser) continue;

                BSTR locationUrl = nullptr;
                result = browser->get_LocationURL(&locationUrl);
                QString openedFolder;
                if (SUCCEEDED(result) && locationUrl) {
                    const QUrl url(QString::fromWCharArray(locationUrl));
                    if (url.isLocalFile()) openedFolder = url.toLocalFile();
                }
                if (locationUrl) SysFreeString(locationUrl);

                if (!openedFolder.isEmpty() &&
                    normalizedExplorerPath(openedFolder) == targetFolder) {
                    // This exact directory is already open. Bring that window forward;
                    // never call SHOpenFolderAndSelectItems for this case, because that
                    // could create a second Explorer window when Windows is configured
                    // to open folders in separate windows.
                    SHANDLE_PTR nativeWindow = 0;
                    if (SUCCEEDED(browser->get_HWND(&nativeWindow)) && nativeWindow) {
                        HWND hwnd = reinterpret_cast<HWND>(nativeWindow);
                        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                        else ShowWindow(hwnd, SW_SHOW);
                        SetForegroundWindow(hwnd);
                    }

                    // Select the target file in the existing Shell view where possible.
                    // If the view automation is unavailable, the existing folder window
                    // is still reused and shown rather than opening a duplicate.
                    IDispatch* document = nullptr;
                    if (SUCCEEDED(browser->get_Document(&document)) && document) {
                        IShellFolderViewDual* view = nullptr;
                        if (SUCCEEDED(document->QueryInterface(IID_PPV_ARGS(&view))) && view) {
                            Folder* shellFolder = nullptr;
                            if (SUCCEEDED(view->get_Folder(&shellFolder)) && shellFolder) {
                                BSTR name = SysAllocString(reinterpret_cast<const OLECHAR*>(fileName.utf16()));
                                FolderItem* folderItem = nullptr;
                                if (name) {
                                    if (SUCCEEDED(shellFolder->ParseName(name, &folderItem)) && folderItem) {
                                        VARIANT selectedItem;
                                        VariantInit(&selectedItem);
                                        V_VT(&selectedItem) = VT_DISPATCH;
                                        V_DISPATCH(&selectedItem) = folderItem;
                                        view->SelectItem(&selectedItem, SVSI_SELECT | SVSI_DESELECTOTHERS |
                                                                    SVSI_FOCUSED | SVSI_ENSUREVISIBLE);
                                        VariantClear(&selectedItem);
                                    }
                                    SysFreeString(name);
                                }
                                shellFolder->Release();
                            }
                            view->Release();
                        }
                        document->Release();
                    }
                    foundExisting = true;
                }
                browser->Release();
            }
        }
        shellWindows->Release();
    }
    if (uninitializeCom) CoUninitialize();
    return foundExisting;
}
#endif

void PlaylistWindow::revealInExplorer(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) return;
#ifdef Q_OS_WIN
    const QString absolutePath = QDir::toNativeSeparators(info.absoluteFilePath());
    const QString folderPath = QDir::toNativeSeparators(info.absolutePath());
    if (activateExistingExplorerFolder(folderPath, info.fileName())) return;

    PIDLIST_ABSOLUTE fullPidl = nullptr;
    if (SUCCEEDED(SHParseDisplayName(reinterpret_cast<PCWSTR>(absolutePath.utf16()), nullptr, &fullPidl, 0, nullptr)) && fullPidl) {
        PIDLIST_ABSOLUTE folderPidl = ILClone(fullPidl);
        if (folderPidl && ILRemoveLastID(folderPidl)) {
            PCUITEMID_CHILD child = ILFindLastID(fullPidl);
            SHOpenFolderAndSelectItems(folderPidl, 1, &child, 0);
        }
        if (folderPidl) CoTaskMemFree(folderPidl);
        CoTaskMemFree(fullPidl);
    }
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
}

void PlaylistWindow::dragEnterEvent(QDragEnterEvent* e){if(e->mimeData()->hasUrls()){e->setDropAction(Qt::CopyAction);e->accept();}else QMainWindow::dragEnterEvent(e);}
void PlaylistWindow::dragMoveEvent(QDragMoveEvent* e){if(e->mimeData()->hasUrls()){e->setDropAction(Qt::CopyAction);e->accept();}else QMainWindow::dragMoveEvent(e);}
void PlaylistWindow::dropEvent(QDropEvent* e){
    const auto paths=pathsFromMime(e->mimeData());
    QStringList files;
    for(const auto& p:paths){QFileInfo fi(p);if(fi.isDir())addFolder(fi.absoluteFilePath());else if(fi.isFile()&&isSupportedMediaPath(p))files<<fi.absoluteFilePath();}
    addFiles(files);
    e->setDropAction(Qt::CopyAction);e->accept();
}
void PlaylistWindow::moveEvent(QMoveEvent* e){QMainWindow::moveEvent(e);if(!snapping_)snapToScreenEdges();emit zOrderMaintenanceRequested();}
void PlaylistWindow::showEvent(QShowEvent* e){
    QMainWindow::showEvent(e);
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (hwnd) {
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                          (style | WS_EX_TOOLWINDOW) & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW));
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
#endif
    emit zOrderMaintenanceRequested();
    emit visibilityChanged(true);
}
void PlaylistWindow::hideEvent(QHideEvent* e) {
    QMainWindow::hideEvent(e);
    emit visibilityChanged(false);
}
void PlaylistWindow::resizeEvent(QResizeEvent* e){QMainWindow::resizeEvent(e);emit zOrderMaintenanceRequested();}
void PlaylistWindow::focusInEvent(QFocusEvent* e){
    QMainWindow::focusInEvent(e);
    emit zOrderMaintenanceRequested();
    if (isActiveWindow()) emit windowActivatedByUser();
}
void PlaylistWindow::changeEvent(QEvent* e){
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::ActivationChange && isActiveWindow()) {
        emit zOrderMaintenanceRequested();
        emit windowActivatedByUser();
    }
}
void PlaylistWindow::closeEvent(QCloseEvent* event){hide();event->ignore();}
bool PlaylistWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    Q_UNUSED(eventType);
    if (message && result && !isMaximized()) {
        const auto* msg = static_cast<MSG*>(message);
        if (msg->message == WM_NCHITTEST) {
            const int sx = static_cast<short>(LOWORD(msg->lParam));
            const int sy = static_cast<short>(HIWORD(msg->lParam));
            const QPoint p = mapFromGlobal(QPoint(sx, sy));
            constexpr int border = 7;
            const bool left = p.x() < border;
            const bool right = p.x() >= width() - border;
            const bool top = p.y() < border;
            const bool bottom = p.y() >= height() - border;
            int hit = HTCLIENT;
            if (top && left) hit = HTTOPLEFT;
            else if (top && right) hit = HTTOPRIGHT;
            else if (bottom && left) hit = HTBOTTOMLEFT;
            else if (bottom && right) hit = HTBOTTOMRIGHT;
            else if (left) hit = HTLEFT;
            else if (right) hit = HTRIGHT;
            else if (top) hit = HTTOP;
            else if (bottom) hit = HTBOTTOM;
            if (hit != HTCLIENT) { *result = hit; return true; }
        }
    }
#else
    Q_UNUSED(eventType); Q_UNUSED(message); Q_UNUSED(result);
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}
void PlaylistWindow::snapToScreenEdges(){
    if(snapping_||isMinimized()||isMaximized())return;
    QScreen* screen=QGuiApplication::screenAt(frameGeometry().center());
    if(!screen)screen=QGuiApplication::primaryScreen();
    if(!screen)return;
    const QRect area=screen->availableGeometry();const QRect frame=frameGeometry();constexpr int threshold=16;
    int nx=x(),ny=y();
    if(qAbs(frame.left()-area.left())<=threshold)nx=area.left();
    if(qAbs(frame.right()-area.right())<=threshold)nx=area.right()-width()+1;
    if(qAbs(frame.top()-area.top())<=threshold)ny=area.top();
    if(qAbs(frame.bottom()-area.bottom())<=threshold)ny=area.bottom()-height()+1;
    if(nx!=x()||ny!=y()){snapping_=true;move(nx,ny);snapping_=false;}
}

#include "playlistwindow.moc"
