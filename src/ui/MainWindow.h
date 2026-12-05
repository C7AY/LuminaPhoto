#pragma once

#include "../core/LibraryDatabase.h"
#include "../core/PhotoModels.h"
#include <QCache>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QMainWindow>
#include <QMovie>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointF>
#include <QPushButton>
#include <QRectF>
#include <QSet>
#include <QIntValidator>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTimer>
#include <array>
#include <cstdint>
#include <functional>

namespace lumina {

class SmoothButtonFilter;
class FilmstripDelegate;

class HistogramWidget : public QWidget {
    Q_OBJECT
public:
    explicit HistogramWidget(QWidget* parent = nullptr);
    void setImage(const QImage& img);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::array<int, 64> histR_{};
    std::array<int, 64> histG_{};
    std::array<int, 64> histB_{};
    int maxCount_ = 1;
    bool hasData_ = false;
};

class SnapSlider : public QSlider {
    Q_OBJECT
public:
    explicit SnapSlider(int minVal, int maxVal, int defaultVal, QWidget* parent = nullptr);

    int defaultValue() const { return defaultVal_; }
    void syncValueSilently(int v);

signals:
    void editStarted();
    void snappedValueChanged(int value);
    void commitRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    int defaultVal_ = 0;
    int prevVal_ = 0;
    bool internalAdjust_ = false;
};

class MagneticSliderRow : public QWidget {
    Q_OBJECT
public:
    explicit MagneticSliderRow(const QString& title,
                               int minVal,
                               int maxVal,
                               int defaultVal = 0,
                               const QString& unitSuffix = QString(),
                               QWidget* parent = nullptr);

    int value() const { return slider_->value(); }
    void setTitle(const QString& title);
    void setValueSilently(int v);
    void refreshTheme();

signals:
    void editStarted();
    void liveValueChanged(int v);
    void valueCommitted(int v);

private:
    void updateReadout(int v);

    int defaultVal_ = 0;
    QString suffix_;
    QLabel* titleLabel_ = nullptr;
    QLabel* valueLabel_ = nullptr;
    QPushButton* resetBtn_ = nullptr;
    SnapSlider* slider_ = nullptr;
};

// Custom Photo Card Delegate & Grid with direct '+' (Add to Album) and '★' (Favorite) corner buttons
class PhotoCardDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    enum ItemRoles {
        StarredRole = Qt::UserRole + 10,
        IsPsdRole = Qt::UserRole + 11,
        HoverRowRole = Qt::UserRole + 12,
        ThumbPixmapRole = Qt::UserRole + 13
    };

    explicit PhotoCardDelegate(QObject* parent = nullptr);

    static QRect cardRect(const QRect& itemRect);
    static QRect thumbRect(const QRect& itemRect);
    static QRect plusButtonRect(const QRect& itemRect);
    static QRect starButtonRect(const QRect& itemRect);

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    QFont psdFont_;
    QFont cardFontNormal_;
    QFont cardFontSelected_;
};

class SidebarItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit SidebarItemDelegate(QObject* parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

class PhotoGridWidget : public QListWidget {
    Q_OBJECT
public:
    using ThumbProvider = std::function<QPixmap(const QString&)>;

    explicit PhotoGridWidget(QWidget* parent = nullptr);

    void setThumbnailProvider(ThumbProvider provider);
    QPixmap thumbnailForPath(const QString& filePath) const;
    QPixmap preparedThumbnailForCard(const QString& filePath, const QRect& thumbR, QRect& dstRectOut) const;
    void invalidatePreparedThumbnail(const QString& filePath);
    void clearPreparedThumbnails();

    int hoveredRow() const { return hoveredRow_; }
    int hoveredBtn() const { return hoveredBtn_; } // 0 = none, 1 = plus, 2 = star
    void syncGridGeometry(int thumbSize);
    void resetSmoothScroll();

signals:
    void cardPlusClicked(int row, const QPoint& globalPos);
    void cardStarClicked(int row);
    void viewportLayoutChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    int hitCornerButton(const QPoint& pos, QModelIndex* idxOut = nullptr) const;
    void stepSmoothScroll();

    ThumbProvider thumbProvider_;
    QTimer* smoothScrollTimer_ = nullptr;
    QElapsedTimer smoothScrollClock_;
    double smoothScrollCur_ = 0.0;
    double smoothScrollTarget_ = 0.0;
    bool smoothScrollActive_ = false;
    mutable QCache<QString, QPixmap> readyThumbCache_;
    mutable QSize readyCacheThumbSize_;
    mutable qreal readyCacheDpr_ = 1.0;
    int hoveredRow_ = -1;
    int hoveredBtn_ = 0;
    int pressedRow_ = -1;
    int pressedBtn_ = 0;
    int lastThumbSize_ = 176;
    int lastLayoutW_ = -1;
    int lastCellW_ = -1;
    int lastCellH_ = -1;
};

// Interactive Editor Canvas: supports Fit/1:1/Wheel/Center zoom, anytime drag panning,
// free-focus interactive crop handles, zero-lag live draggable text overlay, backdrop toggle, grid, and eyedropper.
class EditorCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit EditorCanvasWidget(QWidget* parent = nullptr);

    void setDisplayImage(const QImage& img, bool resetView = false);
    void setActualSizeMode(bool actual);
    void zoomByCenter(double factor);
    void setCropMode(bool enabled, double l, double t, double r, double b);
    void setRegionMode(bool enabled, double l, double t, double r, double b);
    void setLiveTextLayer(const EffectLayer* layer);
    void setShowGrid(bool show);
    void setEyedropperMode(bool enabled);
    void setBackdropMode(CanvasBackdropMode mode);

    bool isActualSize() const { return actualSize_; }
    bool isCropMode() const { return cropMode_; }
    bool isRegionMode() const { return regionMode_; }
    bool isDraggingText() const { return activeDrag_ == DragHandle::DragText; }
    CanvasBackdropMode backdropMode() const { return backdropMode_; }

signals:
    void cropRectAdjusted(double l, double t, double r, double b);
    void regionDragStarted();
    void regionRectAdjusted(double l, double t, double r, double b, bool finalCommit);
    void textPositionDragStarted();
    void textPositionCommitted(double normX, double normY);
    void colorPicked(const QColor& color);
    void zoomStateChanged(bool actualSize);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    enum class DragHandle {
        None,
        PanImage,
        DragText,
        MoveCrop,
        TopLeft,
        Top,
        TopRight,
        Right,
        BottomRight,
        Bottom,
        BottomLeft,
        Left
    };

    double computeFitScale() const;
    double effectiveScale() const;
    QRectF imageScreenRect() const;
    QRectF cropScreenRect(const QRectF& imgRect) const;
    QRectF regionScreenRect(const QRectF& imgRect) const;
    DragHandle hitTestCropHandle(const QPointF& pos, const QRectF& cropRect) const;
    void updateCursorForPos(const QPointF& pos);

    QImage image_;
    QPixmap pixmap_;
    bool hasAlpha_ = false;
    CanvasBackdropMode backdropMode_ = CanvasBackdropMode::None;
    bool actualSize_ = false;
    bool customZoom_ = false;
    double zoomFactor_ = 1.0;
    QPointF panOffset_{0.0, 0.0};

    bool cropMode_ = false;
    double cropL_ = 0.0;
    double cropT_ = 0.0;
    double cropR_ = 1.0;
    double cropB_ = 1.0;

    bool regionMode_ = false;
    double regionL_ = 0.25;
    double regionT_ = 0.25;
    double regionR_ = 0.75;
    double regionB_ = 0.75;

    bool hasLiveText_ = false;
    EffectLayer liveTextLayer_;

    bool showGrid_ = false;
    bool eyedropperMode_ = false;

    DragHandle activeDrag_ = DragHandle::None;
    QPoint dragStartPos_;
    QPointF panStartOffset_{0.0, 0.0};
    QPointF textDragGrabOffset_{0.0, 0.0};
    double startL_ = 0.0, startT_ = 0.0, startR_ = 1.0, startB_ = 1.0;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(LibraryDatabase* db, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPhotoInEditor(const QString& filePath);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct CachedEditorAsset {
        QImage raw;
        QImage screen;
        QImage drag;
        ExifMetadata meta;
        QList<PsdLayerInfo> psdLayers;
        bool isAnimated = false;
    };

    void setupUi();
    void applyTheme();
    void updateThemeIcons();
    void retranslateUi();
    void openSettingsDialog();

    void reloadSidebar();
    void updateSidebarCompactMode();
    void updateSidebarThumbnailsForPath(const QString& filePath);
    void reloadPhotoGrid();
    void refreshGridItemIcon(int row);

    // Bounded LRU priority thumbnail queue (visible viewport cards + small buffer only)
    int targetThumbDecodeDim() const;
    void insertThumbCache(const QString& filePath, const QPixmap& pm, const QSet<QString>& pinnedPaths = QSet<QString>());
    void removeThumbFromCache(const QString& filePath);
    void updateSidebarCoverCache(const QString& filePath, const QPixmap& pm);
    QPair<int, int> visibleGridIndexRange(const QRect& area) const;
    void enqueueThumbnail(const QString& filePath, bool highPriority = false);
    void prioritizeVisibleThumbnails();
    void prioritizeEditorFilmstripThumbnails();
    void pumpThumbnailQueue();

    // Non-blocking background folder scanning with progress dialog
    void startFolderImport(const QString& dirPath, const QString& progressTitle);

    // Library Actions
    void onAddFolderClicked();
    void onScanPicturesClicked();
    void onCreateAlbumClicked();
    void onRegisterAssociationsClicked();
    void onSidebarItemActivated(QListWidgetItem* current);
    void showSidebarContextMenu(const QPoint& pos);
    void pruneMissingFilesAsync();
    void removeMissingPhotoFromView(const QString& filePath);
    void purgePathCaches(const QStringList& paths);
    void onAddSelectedToAlbum();
    void removeSelectedFromCurrentAlbum();
    void setSelectedStarred(bool starred);
    void toggleRowStarred(int row);
    void showRowAlbumMenu(int row, const QPoint& globalPos);
    void showPhotoGridContextMenu(const QPoint& pos);
    void copySelectedPhotoToClipboard();
    void copyCurrentEditorPhoto();
    void deleteSelectedPhotosFromDisk();
    void deletePhotosFromDisk(const QList<PhotoRecord>& targets);

    // Picasa-style People & Faces
    void scheduleFaceScanAsync(int delayMs = 600);
    void runNextFaceScanBatch();
    void openPeopleManagerDialog();
    void updatePersonBanner();
    void updateTrayBarState();
    void removePhotosFromCurrentPerson(const QList<qint64>& photoIds);
    void movePhotosToNewPerson(const QList<qint64>& photoIds);
    void showMovePhotosToPersonMenu(const QList<qint64>& photoIds, const QPoint& globalPos);

    // Editor Actions
    void onOpenEditorForRecord(const PhotoRecord& rec);
    void applyLoadedEditorAsset(const PhotoRecord& rec, const CachedEditorAsset& asset, bool resetView);
    void insertEditorCache(const QString& filePath, const CachedEditorAsset& asset);
    size_t totalEditorCacheBytes() const;
    void releaseEditorResourcesOnExit();
    void preloadNeighborInEditor(int delta);
    void stopEditorMovie();
    void startEditorMovieIfAnimated(const QString& filePath, bool isAnimated);
    void openRelativePhotoInEditor(int delta);
    void setCropEditingEnabled(bool enabled, bool resetViewAfterConfirm = true);
    void setStraightenPanelVisible(bool visible);
    void updateCropReadout(bool forceSpinSync = false);
    void applyManualCropDimensions(bool commitFinal = true);
    void updateBackdropButton();
    void cycleBackdropMode();
    void populateEditorThumbnails();
    void populateEffectTabsAsync(uint64_t seq, const QImage& mini);
    void populateEditorFilmstrip();
    void populateEffectStackList();
    void populateEditorPsdLayers();
    void updateActiveEffectControls();
    void refreshMetadataInspector();
    void syncEditorSliders();
    void rebuildEditorPreviewCaches();
    void refreshEditorPreview(bool resetView = false);
    void scheduleLivePreview();
    void saveEditorEdits();
    void exportEditedPhoto();
    void exportSelectedEditorPsdLayer();
    void copyCurrentMetadata();
    void updateEditorPaneConstraints();
    void adaptLeftPaneLayout(int paneW);
    void updateLeftTabsHeight();
    void updateActiveLayerLabelInStack();

    void addOrSelectEffectLayer(EffectPreset preset, int defaultIntensity = 80);
    void addNewTextLayer();
    int selectedEffectLayerIndex() const;
    void selectEffectLayerById(const QString& layerId);

    void pushUndoState();
    void undoLastEdit();
    void redoLastEdit();
    void updateUndoRedoButtons();

    LibraryDatabase* db_;
    QString currentFolderFilter_;
    qint64 currentAlbumFilter_ = 0;
    qint64 currentPersonFilter_ = 0;
    bool onlyStarredFilter_ = false;
    QString searchQuery_;
    int thumbSize_ = 176;
    bool collectionCollapsed_ = false;
    bool albumsCollapsed_ = false;
    bool foldersCollapsed_ = false;
    bool peopleCollapsed_ = false;
    bool sidebarCompact_ = false;
    bool pruneInFlight_ = false;
    bool faceScanInFlight_ = false;
    qint64 lastPruneMs_ = 0;

    QList<PhotoRecord> currentPhotos_;
    QHash<QString, QPixmap> thumbPixmapCache_;
    QList<QString> thumbCacheOrder_;
    size_t thumbCacheBytes_ = 0;
    QHash<QString, QPixmap> sidebarCoverCache_;
    QSet<QString> sidebarWantedCovers_;
    QSet<QString> failedThumbs_;
    QSet<QString> pendingThumbs_;
    QSet<QString> inFlightThumbs_;
    QList<QString> thumbQueue_;
    QTimer* scrollThumbTimer_ = nullptr;
    QTimer* filmstripThumbTimer_ = nullptr;

    // Byte-budgeted async editor image & metadata cache (LRU max 3 entries / 128 MB)
    QHash<QString, CachedEditorAsset> editorCache_;
    QList<QString> editorCacheOrder_;
    QSet<QString> preloadingEditorPaths_;
    uint64_t editorLoadSeq_ = 0;
    uint64_t thumbJobSeq_ = 0;

    // Animated GIF/WebP playback in Editor
    QMovie* editorMovie_ = nullptr;
    qint64 lastAnimHistMs_ = 0;
    bool animFirstFrame_ = false;

    SmoothButtonFilter* btnFilter_ = nullptr;
    FilmstripDelegate* editorFilmstripDelegate_ = nullptr;

    // Main stack: 0 = Library Grid, 1 = Non-destructive Editor
    QStackedWidget* mainStack_ = nullptr;

    // Library UI
    QWidget* topBar_ = nullptr;
    QLabel* brandLabel_ = nullptr;
    QLabel* zoomLabel_ = nullptr;
    QPushButton* addFolderBtn_ = nullptr;
    QPushButton* newAlbumBtn_ = nullptr;
    QPushButton* assocBtn_ = nullptr;
    QPushButton* libSettingsBtn_ = nullptr;
    QSplitter* libSplitter_ = nullptr;
    QListWidget* sidebarList_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    QPushButton* starredFilterBtn_ = nullptr;
    QSlider* thumbSlider_ = nullptr;
    QStackedWidget* gridContentStack_ = nullptr;
    QWidget* personBanner_ = nullptr;
    QLabel* personBannerFace_ = nullptr;
    QLabel* personBannerTitle_ = nullptr;
    QLineEdit* personNameEdit_ = nullptr;
    QPushButton* personSaveBtn_ = nullptr;
    QPushButton* personMergeBtn_ = nullptr;
    QPushButton* personManageBtn_ = nullptr;
    QPushButton* personHideBtn_ = nullptr;
    QLabel* emptyTitle_ = nullptr;
    QLabel* emptyDesc_ = nullptr;
    QPushButton* emptyAddBtn_ = nullptr;
    QPushButton* emptyScanPicsBtn_ = nullptr;
    PhotoGridWidget* photoGrid_ = nullptr;
    QLabel* statusCountLabel_ = nullptr;

    // Bottom Tray
    QWidget* trayBar_ = nullptr;
    QWidget* trayPersonRow_ = nullptr;
    QWidget* trayAlbumRow_ = nullptr;
    QLabel* trayPersonRowLabel_ = nullptr;
    QPushButton* trayRemoveFromPersonBtn_ = nullptr;
    QPushButton* trayCreateNewPersonBtn_ = nullptr;
    QPushButton* trayMovePersonBtn_ = nullptr;
    QLabel* trayInfoLabel_ = nullptr;
    QPushButton* trayStarBtn_ = nullptr;
    QPushButton* trayUnstarBtn_ = nullptr;
    QLabel* albumLbl_ = nullptr;
    QComboBox* trayAlbumCombo_ = nullptr;
    QPushButton* trayAddToAlbumBtn_ = nullptr;
    QPushButton* trayRemoveFromAlbumBtn_ = nullptr;
    QPushButton* trayNewAlbBtn_ = nullptr;
    QPushButton* trayCopyBtn_ = nullptr;
    QPushButton* trayDeleteDiskBtn_ = nullptr;
    QPushButton* openSelectedBtn_ = nullptr;
    QPushButton* clearSelBtn_ = nullptr;

    // Editor State
    PhotoRecord editingRecord_;
    ExifMetadata editingLoadedMeta_;
    QImage editingRawImage_;
    QImage editingScreenImage_;
    QImage editingDragImage_;
    QImage editingPreviewLayerImage_;
    QList<PsdLayerInfo> editingPsdLayers_;
    QList<PhotoEdits> undoStack_;
    QList<PhotoEdits> redoStack_;
    QString selectedLayerId_;
    bool compareOriginal_ = false;
    bool eyedropperActive_ = false;
    bool stripMetadataOnExport_ = false;
    bool dragPreviewActive_ = false;
    bool editorInitialSplitDone_ = false;
    bool editingIsAnimated_ = false;
    bool cropSpinUndoArmed_ = false;
    QTimer* previewCoalesceTimer_ = nullptr;
    QTimer* dbSaveTimer_ = nullptr;

    // Editor Widgets
    QWidget* edTop_ = nullptr;
    QPushButton* backBtn_ = nullptr;
    QPushButton* edPrevBtn_ = nullptr;
    QPushButton* edNextBtn_ = nullptr;
    QSplitter* edBody_ = nullptr;
    QWidget* edLeftPane_ = nullptr;
    QWidget* edRightPane_ = nullptr;
    QWidget* tabBasicInner_ = nullptr;
    QWidget* tabTuningInner_ = nullptr;
    QWidget* tabProcessInner_ = nullptr;
    QWidget* tabArtInner_ = nullptr;
    QWidget* tabFramesInner_ = nullptr;
    QWidget* rightInner_ = nullptr;
    QListWidget* editorFilmstrip_ = nullptr;
    EditorCanvasWidget* editorCanvas_ = nullptr;
    QWidget* cropCanvasBar_ = nullptr;
    QLabel* ccIconLbl_ = nullptr;
    QLabel* ccTitle_ = nullptr;
    QLineEdit* cropWidthEdit_ = nullptr;
    QLabel* cropTimesLbl_ = nullptr;
    QLineEdit* cropHeightEdit_ = nullptr;
    QLabel* cropPxUnitLbl_ = nullptr;
    QLabel* cropCanvasInfoLabel_ = nullptr;
    QPushButton* canvasApplyCropBtn_ = nullptr;
    QPushButton* canvasResetCropBtn_ = nullptr;
    QPushButton* canvasCloseCropBtn_ = nullptr;
    QLineEdit* editorCaptionEdit_ = nullptr;
    QWidget* edBottomBar_ = nullptr;
    QPushButton* rotLeftBtn_ = nullptr;
    QPushButton* rotRightBtn_ = nullptr;
    QLabel* editorMetaStatus_ = nullptr;
    QPushButton* edRevealBtn_ = nullptr;
    QPushButton* edCopyPhotoBtn_ = nullptr;
    QPushButton* editorStarBtn_ = nullptr;
    QPushButton* editorCompareBtn_ = nullptr;
    QPushButton* editorZoomBtn_ = nullptr;
    QPushButton* edBackdropBtn_ = nullptr;
    QPushButton* undoBtn_ = nullptr;
    QPushButton* redoBtn_ = nullptr;
    QPushButton* resetEditsBtn_ = nullptr;
    QPushButton* edRightToggleBtn_ = nullptr;
    QPushButton* edSettingsBtn_ = nullptr;
    QPushButton* exportBtn_ = nullptr;
    QPushButton* eyedropperBtn_ = nullptr;

    QTabWidget* edTabs_ = nullptr;
    QListWidget* basicTilesList_ = nullptr;
    QWidget* cropBarWidget_ = nullptr;
    QLabel* cropHint_ = nullptr;
    QPushButton* applyCropBtn_ = nullptr;
    QPushButton* resetCropBtn_ = nullptr;
    QWidget* basicAdjustWidget_ = nullptr;
    QPushButton* resetBasicBtn_ = nullptr;
    QPushButton* autoColorBtn_ = nullptr;
    QPushButton* resetTuningBtn_ = nullptr;
    QListWidget* processEffectsList_ = nullptr;
    QListWidget* artEffectsList_ = nullptr;
    QListWidget* frameEffectsList_ = nullptr;

    // Contextual Active Effect / Text Settings Box
    QWidget* activeEffectBox_ = nullptr;
    QLabel* activeEffectTitle_ = nullptr;
    QPushButton* removeSelectedEffBtn_ = nullptr;
    QWidget* textControlsWidget_ = nullptr;
    QLabel* textDragHint_ = nullptr;
    QLineEdit* textLayerEdit_ = nullptr;
    MagneticSliderRow* textLayerSizeRow_ = nullptr;
    QPushButton* textColorBtn_ = nullptr;
    QPushButton* addAnotherTextBtn_ = nullptr;
    QWidget* pixelateRegionWidget_ = nullptr;
    QPushButton* pixelateRegionToggleBtn_ = nullptr;
    QPushButton* pixelateRegionResetBtn_ = nullptr;
    MagneticSliderRow* effectIntensityRow_ = nullptr;
    MagneticSliderRow* effectParam2Row_ = nullptr;

    // Right Inspector: Photoshop-style Layer Stack + Histogram + EXIF & AI Metadata + PSD Layers
    QLabel* stackHeader_ = nullptr;
    QLabel* stackHint_ = nullptr;
    QListWidget* effectStackList_ = nullptr;
    QPushButton* layerUpBtn_ = nullptr;
    QPushButton* layerDownBtn_ = nullptr;
    QPushButton* layerDeleteBtn_ = nullptr;
    QLabel* histTitle_ = nullptr;
    HistogramWidget* histogramWidget_ = nullptr;
    QLabel* editorExifLabel_ = nullptr;
    QPlainTextEdit* metadataTextEdit_ = nullptr;
    QPushButton* copyMetaBtn_ = nullptr;
    QPushButton* stripMetaBtn_ = nullptr;
    QLabel* metaHintLabel_ = nullptr;
    QLabel* editorLayersTitle_ = nullptr;
    QListWidget* editorPsdLayers_ = nullptr;
    QPushButton* editorExportPsdLayerBtn_ = nullptr;

    // Tab 1: Basic straighten slider
    MagneticSliderRow* straightenRow_ = nullptr;

    // Tab 2: Light & Color sliders
    MagneticSliderRow* brightnessRow_ = nullptr;
    MagneticSliderRow* highlightsRow_ = nullptr;
    MagneticSliderRow* shadowsRow_ = nullptr;
    MagneticSliderRow* contrastRow_ = nullptr;
    MagneticSliderRow* saturationRow_ = nullptr;
    MagneticSliderRow* tempRow_ = nullptr;
    MagneticSliderRow* tintRow_ = nullptr;
    MagneticSliderRow* hueShiftRow_ = nullptr;
};

} // namespace lumina

