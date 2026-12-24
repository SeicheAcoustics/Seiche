#include "MainWindow.h"
#include "UndoCommands.h"
#include "LibraryPanel.h"
#include "PropertyPanel.h"
#include "AssetsPanel.h"
#include "BottomToolbar.h"
#include "IconUtils.h"
#include "TranslationManager.h"
#include "acoustics/SimulationWorker.h"
#include "acoustics/SimulationQueue.h"
#include "SimulationQueuePanel.h"
#include "SimulationQueueWindow.h"
#include "core/ProjectFile.h"
#include "core/Types.h"
#include "utils/ResourcePath.h"
#include "dialogs/SettingsDialogs.h"
#include "dialogs/AudioComparisonDialog.h"
#include "dialogs/RenderOptionsDialog.h"

#include <QMenuBar>
#include <QActionGroup>
#include <QToolBar>
#include <QSplitter>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStatusBar>
#include <QApplication>
#include <QCloseEvent>
#include <QPixmapCache>
#include <QSettings>
#include <QThread>
#include <QProgressDialog>
#include <QDesktopServices>
#include <QUrl>
#include <QScrollArea>
#include <QTimer>
#include <QImage>
#include <QPixmap>
#include <algorithm>
#include <cmath>

namespace {

prs::Color3i linearSurfaceColorToDisplay(const prs::Color3f& c) {
    auto linearToSrgbByte = [](float v) -> int {
        v = std::clamp(v, 0.0f, 1.0f);
        float srgb = std::pow(v, 1.0f / 2.2f);
        return static_cast<int>(std::lround(srgb * 255.0f));
    };
    return {linearToSrgbByte(c[0]), linearToSrgbByte(c[1]), linearToSrgbByte(c[2])};
}

QPixmap loadSurfaceTextureThumbnail(prs::Viewport3D* vp, int surfIdx) {
    auto mat = vp->getSurfaceMaterial(surfIdx);
    if (!mat || !vp->isSurfaceTextureActive(surfIdx) || mat->texturePath.empty())
        return {};
    QString resolved = prs::resolveMaterialTexturePath(QString::fromStdString(mat->texturePath));
    // Decode each texture once; swatches are small, so cache a downscaled copy.
    QPixmap thumb;
    if (!QPixmapCache::find(resolved, &thumb)) {
        QImage img(resolved);
        if (img.isNull())
            return {};
        thumb = QPixmap::fromImage(img.width() > 256 || img.height() > 256
            ? img.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation) : img);
        QPixmapCache::insert(resolved, thumb);
    }
    return thumb;
}

} // namespace

namespace prs {

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Seiche");
    resize(1200, 800);

    undoStack_ = new QUndoStack(this);
    connect(undoStack_, &QUndoStack::cleanChanged, [this](bool) {
        projectDirty_ = !undoStack_->isClean();
        updateTitle();
    });

    autoSaveTimer_ = new QTimer(this);
    connect(autoSaveTimer_, &QTimer::timeout, this, [this]() {
        if (projectDirty_ && !currentProjectFile_.isEmpty()) {
            if (saveProjectToFile(currentProjectFile_, true))
                statusBar()->showMessage("Auto-saved", 3000);
            else
                statusBar()->showMessage("Auto-save failed", 5000);
        }
    });

    simQueue_         = new SimulationQueue(this);
    simQueueWindow_   = new SimulationQueueWindow(simQueue_, this);

    setupMenus();
    setupToolbars();
    setupCentralWidget();
    connectSignals();
    updateRecentProjectsMenu();
    configureAutoSaveTimer();

    propertyPanel_->setPropertyContext(PropertyPanel::Context::Room);
    statusBar()->showMessage("Ready");
}

void MainWindow::setupMenus() {
    auto* fileMenu = menuBar()->addMenu("&File");
    actNewProject_    = fileMenu->addAction("&New Project", QKeySequence::New, this, &MainWindow::onNewProject);
    actOpenProject_   = fileMenu->addAction("&Open Project...", QKeySequence::Open, this, &MainWindow::onOpenProject);
    actSaveProject_   = fileMenu->addAction("&Save Project", QKeySequence::Save, this, &MainWindow::onSaveProject);
    actSaveAsProject_ = fileMenu->addAction("Save Project &As...", QKeySequence("Ctrl+Shift+S"), this, &MainWindow::onSaveProjectAs);
    fileMenu->addSeparator();
    recentProjectsMenu_ = fileMenu->addMenu("Recent Projects");
    recentProjectsMenu_->addAction("(empty)")->setEnabled(false);
    fileMenu->addSeparator();
    actExit_ = fileMenu->addAction("E&xit", QKeySequence::Quit, this, &MainWindow::onExit);

    auto* editMenu = menuBar()->addMenu("&Edit");
    actUndo_ = undoStack_->createUndoAction(this, "&Undo");
    actUndo_->setShortcut(QKeySequence::Undo);
    editMenu->addAction(actUndo_);
    actRedo_ = undoStack_->createRedoAction(this, "&Redo");
    actRedo_->setShortcut(QKeySequence("Ctrl+Y"));
    editMenu->addAction(actRedo_);
    editMenu->addSeparator();
    actCut_ = editMenu->addAction("Cu&t", QKeySequence::Cut, this, [this]() {
        if (viewport_->activePointIndex() >= 0) {
            clipboardPoint_ = viewport_->placedPoints()[viewport_->activePointIndex()];
            undoStack_->push(new RemovePointCommand(viewport_, viewport_->activePointIndex()));
        }
    });
    actCopy_ = editMenu->addAction("&Copy", QKeySequence::Copy, this, [this]() {
        if (viewport_->activePointIndex() >= 0)
            clipboardPoint_ = viewport_->placedPoints()[viewport_->activePointIndex()];
    });
    actPaste_ = editMenu->addAction("&Paste", QKeySequence::Paste, this, [this]() {
        if (clipboardPoint_.has_value())
            undoStack_->push(new AddPointCommand(viewport_, *clipboardPoint_));
    });
    actDelete_ = editMenu->addAction("&Delete", QKeySequence::Delete, this, [this]() {
        auto& sel = viewport_->selectedPointIndices();
        if (!sel.empty()) {
            undoStack_->beginMacro("Delete Selected Points");
            std::vector<int> sorted(sel.rbegin(), sel.rend());
            for (int idx : sorted)
                undoStack_->push(new RemovePointCommand(viewport_, idx));
            undoStack_->endMacro();
            viewport_->clearPointSelection();
        } else if (viewport_->activePointIndex() >= 0) {
            undoStack_->push(new RemovePointCommand(viewport_, viewport_->activePointIndex()));
        }
    });
    editMenu->addSeparator();
    actSelectAll_ = editMenu->addAction("Select &All", QKeySequence::SelectAll, this, [this]() {
        if (viewport_->hasModel() && !viewport_->placedPoints().empty()) {
            viewport_->selectAllPoints();
            syncPropertyPanelContext();
        }
    });

    auto* viewMenu = menuBar()->addMenu("&View");
    actSimQueue_   = viewMenu->addAction("Simulation &Queue", this, &MainWindow::onShowSimQueue);
    viewMenu->addAction("&Reset Camera", this, [this]() { viewport_->resetCamera(); });

    settingsMenu_ = menuBar()->addMenu("&Settings");
    actPreferences_ = settingsMenu_->addAction("&Preferences...", this, [this]() {
        PreferencesDialog dlg(this);
        dlg.exec();
        configureAutoSaveTimer();
    });
    actDisplaySettings_ = settingsMenu_->addAction("&Display Settings...", this, [this]() {
        DisplaySettingsDialog dlg(this);
        connect(&dlg, &DisplaySettingsDialog::settingsChanged, this, [this]() {
            viewport_->applyDisplaySettings();
        });
        dlg.exec();
    });
    actAudioSettings_ = settingsMenu_->addAction("&Audio Settings...", this, [this]() {
        AudioSettingsDialog dlg(this);
        dlg.exec();
    });
    actSimSettings_ = settingsMenu_->addAction("Si&mulation Settings...", this, [this]() {
        SimulationSettingsDialog dlg(this);
        dlg.exec();
    });
    settingsMenu_->addSeparator();
    actKeyboardShortcuts_ = settingsMenu_->addAction("&Keyboard Shortcuts...", this, [this]() {
        KeyboardShortcutsDialog dlg(this);
        dlg.exec();
    });

    settingsMenu_->addSeparator();
    auto* languageMenu = settingsMenu_->addMenu("Language");
    auto* englishAction = languageMenu->addAction("English");
    auto* chineseAction = languageMenu->addAction("Simplified Chinese");
    englishAction->setCheckable(true);
    chineseAction->setCheckable(true);
    auto* languageGroup = new QActionGroup(this);
    languageGroup->setExclusive(true);
    languageGroup->addAction(englishAction);
    languageGroup->addAction(chineseAction);
    englishAction->setChecked(!TranslationManager::instance().isChinese());
    chineseAction->setChecked(TranslationManager::instance().isChinese());
    connect(englishAction, &QAction::triggered, this, []() {
        TranslationManager::instance().setLanguage(QStringLiteral("en"));
    });
    connect(chineseAction, &QAction::triggered, this, []() {
        TranslationManager::instance().setLanguage(QStringLiteral("zh_CN"));
    });

    auto* helpMenu = menuBar()->addMenu("&Help");
    helpMenu->addAction("&About Seiche Acoustics", this, [this]() {
        QMessageBox box(this);
        box.setWindowTitle("About Seiche Acoustics");
        box.setIconPixmap(iconFromSvgResource(":/logo.svg", 64).pixmap(64, 64));
        box.setTextFormat(Qt::RichText);
        box.setTextInteractionFlags(Qt::TextBrowserInteraction); // opens the link
        box.setText(QString("<h3>Seiche</h3><p>Version %1</p>"
                            "<p>Created by Evan Matthews and William Chen.</p>"
                            "<p><a href=\"https://github.com/SeicheAcoustics/Seiche/graphs/contributors\">"
                            "All contributors on GitHub</a></p>")
                        .arg(QCoreApplication::applicationVersion()));
        box.exec();
    });
}

void MainWindow::setupToolbars() {
    topToolbar_ = addToolBar("Tools");
    topToolbar_->setMovable(false);
    topToolbar_->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    topToolbar_->setIconSize(QSize(32, 32));

    // Expanding spacers on both ends center the tool buttons.
    auto addSpacer = [this]() {
        auto* spacer = new QWidget;
        spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        topToolbar_->addWidget(spacer);
    };
    addSpacer();

    actToolMove_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/move.svg"), "Move");
    actToolMove_->setCheckable(true);
    actToolMove_->setToolTip("Drag placed points to new positions");
    connect(actToolMove_, &QAction::toggled, [this](bool checked) {
        if (checked && actToolMeasure_ && actToolMeasure_->isChecked())
            actToolMeasure_->setChecked(false);
        viewport_->setMoveMode(checked);
    });

    actToolCopy_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/copy.svg"), "Copy");
    connect(actToolCopy_, &QAction::triggered, [this]() {
        if (viewport_->activePointIndex() >= 0)
            clipboardPoint_ = viewport_->placedPoints()[viewport_->activePointIndex()];
    });

    actToolCut_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/cut.svg"), "Cut");
    connect(actToolCut_, &QAction::triggered, [this]() {
        if (viewport_->activePointIndex() >= 0) {
            clipboardPoint_ = viewport_->placedPoints()[viewport_->activePointIndex()];
            undoStack_->push(new RemovePointCommand(viewport_, viewport_->activePointIndex()));
        }
    });

    actToolPaste_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/paste.svg"), "Paste");
    connect(actToolPaste_, &QAction::triggered, [this]() {
        if (clipboardPoint_.has_value())
            undoStack_->push(new AddPointCommand(viewport_, *clipboardPoint_));
    });

    actToolDelete_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/delete.svg"), "Delete");
    connect(actToolDelete_, &QAction::triggered, actDelete_, &QAction::trigger);

    actToolMeasure_ = topToolbar_->addAction(iconFromSvgResource(":/toolbar/measure.svg"), "Measure");
    actToolMeasure_->setCheckable(true);
    connect(actToolMeasure_, &QAction::toggled, [this](bool checked) {
        if (checked && actToolMove_ && actToolMove_->isChecked())
            actToolMove_->setChecked(false);
        viewport_->setMeasureMode(checked);
    });

    addSpacer();
}

void MainWindow::setupCentralWidget() {
    auto* centralWidget = new QWidget;
    auto* mainLayout    = new QVBoxLayout(centralWidget);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setHandleWidth(8); // default is ~1 px on macOS, too small to grab

    // Left: Library panel
    libraryPanel_ = new LibraryPanel;
    libraryPanel_->setMinimumWidth(160);
    splitter->addWidget(libraryPanel_);

    // Center: 3D viewport
    viewport_ = new Viewport3D;
    splitter->addWidget(viewport_);

    // Right: stacked property + assets
    propertyPanel_ = new PropertyPanel;
    assetsPanel_   = new AssetsPanel;

    auto* propertyScroll = new QScrollArea;
    propertyScroll->setWidgetResizable(true);
    propertyScroll->setFrameShape(QFrame::NoFrame);
    propertyScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    propertyScroll->setWidget(propertyPanel_);

    auto* rightSplitter = new QSplitter(Qt::Vertical);
    rightSplitter->setHandleWidth(8);
    rightSplitter->addWidget(propertyScroll);
    rightSplitter->addWidget(assetsPanel_);
    // Let Assets expand; allow Property to shrink.
    rightSplitter->setStretchFactor(0, 1);
    rightSplitter->setStretchFactor(1, 1);
    rightSplitter->setCollapsible(0, false);
    rightSplitter->setCollapsible(1, false);
    rightSplitter->setMinimumWidth(240);
    assetsPanel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    propertyPanel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    // Set default split after layout is computed.
    // Target: Property ~35%, Assets ~65% (matches desired default).
    QTimer::singleShot(0, rightSplitter, [rightSplitter]() {
        int h = rightSplitter->height();
        if (h <= 0) {
            rightSplitter->setSizes({350, 650});
            return;
        }
        rightSplitter->setSizes({static_cast<int>(h * 0.35), static_cast<int>(h * 0.65)});
    });

    splitter->addWidget(rightSplitter);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    splitter->setCollapsible(0, false);
    // Viewport absorbs the rest; library starts at 220 px and is user-resizable.
    splitter->setSizes({220, 1000, 300});

    mainLayout->addWidget(splitter, 1);

    // Bottom toolbar
    bottomToolbar_ = new BottomToolbar;
    mainLayout->addWidget(bottomToolbar_);

    setCentralWidget(centralWidget);
}

void MainWindow::connectSignals() {
    // Viewport signals
    connect(viewport_, &Viewport3D::modelLoaded,           this, &MainWindow::onModelLoaded);
    connect(viewport_, &Viewport3D::meshOpenWarning, this, [this](int boundaryEdges) {
        QMessageBox::warning(this, "Open Mesh Detected",
            QString("The loaded mesh has %1 non-manifold/boundary edge(s) and is not watertight.\n\n"
                    "Acoustic simulation results may be inaccurate for open meshes.")
            .arg(boundaryEdges));
    });
    connect(viewport_, &Viewport3D::pointPlaced,           this, &MainWindow::onPointSelected);
    connect(viewport_, &Viewport3D::pointSelected,         this, &MainWindow::onPointSelected);
    connect(viewport_, &Viewport3D::pointDeselected,       this, &MainWindow::onPointDeselected);
    connect(viewport_, &Viewport3D::surfaceSelected,       this, &MainWindow::onSurfaceSelected);
    connect(viewport_, &Viewport3D::surfaceDeselected,     this, &MainWindow::onSurfaceDeselected);
    connect(viewport_, &Viewport3D::placementModeChanged,  this, &MainWindow::onPlacementModeChanged);
    connect(viewport_, &Viewport3D::scaleChanged,          this, &MainWindow::onScaleChanged);

    connect(viewport_, &Viewport3D::measurementResult, [this](float dist) {
        statusBar()->showMessage(QString("Distance: %1 m").arg(dist, 0, 'f', 3));
    });

    connect(viewport_, &Viewport3D::moveFinished,
        [this](int index, const PlacedPoint& oldState, const PlacedPoint& newState) {
            undoStack_->push(new MovePointCommand(viewport_, index, oldState, newState));
        });

    // Assets panel -> viewport (surface selection from gallery click)
    connect(assetsPanel_, &AssetsPanel::surfaceClicked, [this](int surfIdx, const QString&) {
        viewport_->selectSurface(surfIdx);
    });
    connect(assetsPanel_, &AssetsPanel::surfaceTreeChanged, this, [this]() {
        if (!viewport_->hasModel()) return;
        QString model = QFileInfo(viewport_->meshData().filePath()).absoluteFilePath();
        if (!saveSurfaceGroups(model, assetsPanel_->surfaceTree()))
            statusBar()->showMessage("Could not save surface groups to user profile", 5000);
    });

    // Bottom toolbar
    connect(bottomToolbar_, &BottomToolbar::importRoomClicked,   this, &MainWindow::onImportRoom);
    connect(bottomToolbar_, &BottomToolbar::addSourceClicked,   this, &MainWindow::onAddSourcePlacement);
    connect(bottomToolbar_, &BottomToolbar::addListenerClicked, this, &MainWindow::onAddListenerPlacement);
    connect(bottomToolbar_, &BottomToolbar::renderClicked,      this, &MainWindow::onRender);

    // Simulation queue
    connect(simQueue_, &SimulationQueue::jobFinished, this, [this](int, const QString& outputDir) {
        updateTitle();
        auto answer = QMessageBox::question(this, "Simulation Complete",
            "Output saved to:\n" + outputDir + "\n\nCompare audio files?",
            QMessageBox::Yes | QMessageBox::No);
        if (answer == QMessageBox::Yes) {
            auto* dlg = new AudioComparisonDialog(outputDir, this);
            dlg->setAttribute(Qt::WA_DeleteOnClose);
            dlg->show();
        }
        statusBar()->showMessage("Simulation complete: " + outputDir);
    });
    connect(simQueueWindow_->panel(), &SimulationQueuePanel::openResults, this, [this](const QString& outputDir) {
        auto* dlg = new AudioComparisonDialog(outputDir, this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
    });

    connect(simQueue_, &SimulationQueue::jobError, this, [this](int, const QString& msg) {
        updateTitle();
        if (msg != "Cancelled")
            QMessageBox::warning(this, "Simulation Failed", msg);
        else
            statusBar()->showMessage("Simulation cancelled");
    });

    // Property panel -> viewport
    connect(propertyPanel_, &PropertyPanel::scaleChanged, [this](float v) {
        viewport_->setScaleFactor(v);
        markProjectDirty();
    });
    connect(propertyPanel_, &PropertyPanel::pointDistanceChanged, [this](float v) {
        viewport_->updateActivePointDistance(v);
        markProjectDirty();
    });
    connect(propertyPanel_, &PropertyPanel::setPointSource, [this]() {
        viewport_->setActivePointType(POINT_TYPE_SOURCE);
        propertyPanel_->setPointType(POINT_TYPE_SOURCE);
        propertyPanel_->setOrientationControlsVisible(false);
        refreshAssetsPointLists();
        markProjectDirty();
        viewport_->update();
    });
    connect(propertyPanel_, &PropertyPanel::setPointListener, [this]() {
        viewport_->setActivePointType(POINT_TYPE_LISTENER);
        propertyPanel_->setPointType(POINT_TYPE_LISTENER);
        propertyPanel_->setOrientationControlsVisible(true);
        int idx = viewport_->activePointIndex();
        if (idx >= 0 && idx < static_cast<int>(viewport_->placedPoints().size()))
            propertyPanel_->setPointOrientationYaw(viewport_->placedPoints()[idx].orientationYaw);
        refreshAssetsPointLists();
        markProjectDirty();
        viewport_->update();
    });
    connect(propertyPanel_, &PropertyPanel::pointOrientationYawChanged, [this](float yaw) {
        int idx = viewport_->activePointIndex();
        if (idx >= 0 && idx < static_cast<int>(viewport_->placedPoints().size())) {
            viewport_->placedPoints()[idx].orientationYaw = yaw;
            markProjectDirty();
            viewport_->update();
        }
    });
    connect(propertyPanel_, &PropertyPanel::deletePoint, [this]() {
        int idx = viewport_->activePointIndex();
        if (idx >= 0)
            undoStack_->push(new RemovePointCommand(viewport_, idx));
    });
    connect(propertyPanel_, &PropertyPanel::deselectPoint, [this]() {
        viewport_->deselectPoint();
    });
    connect(propertyPanel_, &PropertyPanel::toggleTexture, [this]() {
        int si = viewport_->selectedSurfaceIndex();
        if (si >= 0) {
            viewport_->toggleSurfaceTexture(si);
            markProjectDirty();
        }
    });
    connect(propertyPanel_, &PropertyPanel::loadTexture, [this]() {
        QString path = QFileDialog::getOpenFileName(this,
            "Load Texture Image", QString(),
            "Images (*.png *.jpg *.jpeg *.bmp);;All files (*.*)");
        if (!path.isEmpty()) {
            if (viewport_->loadTexture(path)) {
                markProjectDirty();
                statusBar()->showMessage("Texture loaded: " + QFileInfo(path).fileName());
            } else {
                QMessageBox::warning(this, "Error", "Failed to load texture image.");
            }
        }
    });
    connect(propertyPanel_, &PropertyPanel::deselectSurface, [this]() {
        viewport_->deselectSurface();
    });
    connect(propertyPanel_, &PropertyPanel::pointNameChanged, [this](const QString& name) {
        int idx = viewport_->activePointIndex();
        if (idx >= 0 && idx < static_cast<int>(viewport_->placedPoints().size())) {
            viewport_->placedPoints()[idx].name = name.toStdString();
            refreshAssetsPointLists();
            markProjectDirty();
        }
    });
    connect(propertyPanel_, &PropertyPanel::pointVolumeChanged, [this](float vol) {
        int idx = viewport_->activePointIndex();
        if (idx >= 0 && idx < static_cast<int>(viewport_->placedPoints().size())) {
            viewport_->placedPoints()[idx].volume = vol;
            markProjectDirty();
        }
    });
    connect(propertyPanel_, &PropertyPanel::selectPointAudioFile, [this]() {
        int idx = viewport_->activePointIndex();
        if (idx < 0) return;
        QString path = QFileDialog::getOpenFileName(this,
            "Select Audio File", defaultProjectDir(),
            "Audio files (*.wav *.mp3 *.flac *.ogg);;All files (*.*)");
        if (path.isEmpty()) return;
        viewport_->placedPoints()[idx].audioFile = path.toStdString();
        propertyPanel_->setPointAudioFile(QFileInfo(path).fileName());
        markProjectDirty();
    });

    // Surface material change -> PropertyPanel update
    connect(viewport_, &Viewport3D::surfaceMaterialChanged,
        [this](int index, const QString& materialName) {
            if (index == viewport_->selectedSurfaceIndex())
                propertyPanel_->setMaterialName(materialName);
            markProjectDirty();
        });
    connect(viewport_, &Viewport3D::surfaceAppearanceChanged, this, &MainWindow::updateMaterialPreview);

    // Library panel -> sound file selection
    connect(libraryPanel_, &LibraryPanel::soundFileSelected, [this](const QString& path) {
        int idx = viewport_->activePointIndex();
        if (idx >= 0 && viewport_->placedPoints()[idx].pointType == POINT_TYPE_SOURCE) {
            viewport_->placedPoints()[idx].audioFile = path.toStdString();
            propertyPanel_->setPointAudioFile(QFileInfo(path).fileName());
            markProjectDirty();
            statusBar()->showMessage("Audio assigned to source: " + QFileInfo(path).fileName());
        } else {
            soundSourceFile_ = path;
            markProjectDirty();
            statusBar()->showMessage("Sound loaded: " + path);
        }
    });

    // Library panel -> viewport (material selection)
    connect(libraryPanel_, &LibraryPanel::materialSelected,
        [this](const Material& mat) {
            int si = viewport_->selectedSurfaceIndex();
            if (si >= 0) {
                viewport_->assignMaterial(si, mat);
            }
        });

    connect(viewport_, &Viewport3D::placedPointsChanged, this, &MainWindow::refreshAssetsPointLists);
    connect(assetsPanel_, &AssetsPanel::pointListClicked, this, [this](int idx) {
        viewport_->selectPoint(idx);
    });
    connect(viewport_, &Viewport3D::pointSelected, this, [this](int) { refreshAssetsPointLists(); });
    connect(viewport_, &Viewport3D::pointDeselected, this, [this]() { refreshAssetsPointLists(); });

    refreshAssetsPointLists();
    updatePlacementToolbar();
}

// ==================== Slots ====================

bool MainWindow::confirmDiscardChanges(const QString& message) {
    if (!projectDirty_) return true;
    auto res = QMessageBox::question(this, "Unsaved Changes", message,
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (res == QMessageBox::Cancel) return false;
    if (res == QMessageBox::Save) return onSaveProject();
    return true;
}

void MainWindow::markProjectDirty() {
    if (!projectDirty_) {
        projectDirty_ = true;
        updateTitle();
    }
}

void MainWindow::onNewProject() {
    if (!confirmDiscardChanges("Save current project before creating a new one?"))
        return;

    QString path = QFileDialog::getOpenFileName(this,
        "Select Room Model for New Project", defaultProjectDir(),
        "3D Models (*.stl *.obj);;STL files (*.stl);;OBJ files (*.obj);;All files (*.*)");
    if (path.isEmpty()) return;

    if (!viewport_->loadModel(path)) {
        QMessageBox::warning(this, "Error", "Failed to load 3D model: " + path);
        return;
    }

    sceneManager_.clearAll();
    soundSourceFile_.clear();
    currentProjectFile_.clear();
    undoStack_->clear();
    projectDirty_ = false;
    updateTitle();
    statusBar()->showMessage("New project created with: " + QFileInfo(path).fileName());
}

void MainWindow::onOpenProject() {
    if (!confirmDiscardChanges("Save current project before opening another?"))
        return;

    QString path = QFileDialog::getOpenFileName(this,
        "Open Project", defaultProjectDir(),
        "Room Projects (*.room);;3D Models (*.stl *.obj);;All files (*.*)");
    if (path.isEmpty()) return;

    if (path.endsWith(".stl", Qt::CaseInsensitive) || path.endsWith(".obj", Qt::CaseInsensitive)) {
        if (viewport_->loadModel(path)) {
            undoStack_->clear();
            statusBar()->showMessage("Loaded: " + path);
        } else {
            QMessageBox::warning(this, "Error", "Failed to load 3D model: " + path);
        }
        return;
    }

    if (openProjectFile(path))
        addRecentProject(path);
}

bool MainWindow::openProjectFile(const QString& path) {
    auto data = ProjectFile::load(path);
    if (!data) {
        QMessageBox::warning(this, "Error", "Failed to load project: " + path);
        return false;
    }

    if (!data->stlFilePath.isEmpty()) {
        QString stlPath = data->stlFilePath;
        if (QFileInfo(stlPath).isRelative())
            stlPath = QFileInfo(path).dir().filePath(stlPath);

        if (!viewport_->loadModel(stlPath)) {
            QMessageBox::warning(this, "Error", "Failed to load 3D model: " + stlPath);
            return false;
        }
    }

    viewport_->setScaleFactor(data->scaleFactor);

    for (int i = 0; i < static_cast<int>(data->surfaceColors.size()); ++i)
        viewport_->setSurfaceColor(i, data->surfaceColors[i]);
    // After colors: a material sets its own color and texture.
    for (int i = 0; i < static_cast<int>(data->surfaceMaterials.size()); ++i)
        if (data->surfaceMaterials[i])
            viewport_->assignMaterial(i, *data->surfaceMaterials[i]);

    viewport_->clearPlacedPoints();
    viewport_->restorePlacedPoints(data->placedPoints);

    soundSourceFile_ = data->soundSourceFile;
    currentProjectFile_ = path;
    undoStack_->clear();
    projectDirty_ = false;
    updateTitle();
    statusBar()->showMessage("Project opened: " + path);
    return true;
}

bool MainWindow::onSaveProject() {
    if (currentProjectFile_.isEmpty())
        return onSaveProjectAs();
    return saveProjectToFile(currentProjectFile_);
}

bool MainWindow::onSaveProjectAs() {
    QString path = QFileDialog::getSaveFileName(this,
        "Save Project As", defaultProjectDir(), "Room Projects (*.room)");
    if (path.isEmpty()) return false;
    if (!path.endsWith(".room", Qt::CaseInsensitive))
        path += ".room";
    return saveProjectToFile(path);
}

bool MainWindow::saveProjectToFile(const QString& filepath, bool silent) {
    ProjectData data;
    data.stlFilePath = viewport_->hasModel() ? viewport_->meshData().filePath() : QString();
    data.scaleFactor = viewport_->scaleFactor();
    data.surfaceColors = viewport_->surfaceColors();
    for (int i = 0; i < static_cast<int>(viewport_->surfaces().size()); ++i)
        data.surfaceMaterials.push_back(viewport_->getSurfaceMaterial(i));
    data.placedPoints = viewport_->placedPoints();
    data.soundSourceFile = soundSourceFile_;

    if (ProjectFile::save(filepath, data)) {
        currentProjectFile_ = filepath;
        undoStack_->setClean();
        projectDirty_ = false;
        addRecentProject(filepath);
        updateTitle();
        if (!silent)
            statusBar()->showMessage("Saved: " + filepath);
        return true;
    } else {
        if (!silent)
            QMessageBox::warning(this, "Error", "Failed to save project.");
        return false;
    }
}

void MainWindow::addRecentProject(const QString& filepath) {
    QSettings settings("Seiche", "Seiche");
    QStringList recent = settings.value("recentProjects").toStringList();
    recent.removeAll(filepath);
    recent.prepend(filepath);
    while (recent.size() > 5)
        recent.removeLast();
    settings.setValue("recentProjects", recent);
    updateRecentProjectsMenu();
}

void MainWindow::updateRecentProjectsMenu() {
    recentProjectsMenu_->clear();
    QSettings settings("Seiche", "Seiche");
    QStringList recent = settings.value("recentProjects").toStringList();

    if (recent.isEmpty()) {
        recentProjectsMenu_->addAction("(empty)")->setEnabled(false);
        return;
    }

    for (auto& path : recent) {
        QFileInfo fi(path);
        recentProjectsMenu_->addAction(fi.fileName(), [this, path]() {
            if (!confirmDiscardChanges("Save current project before opening another?"))
                return;
            openProjectFile(path);
        });
    }
    recentProjectsMenu_->addSeparator();
    recentProjectsMenu_->addAction("Clear Recent", [this]() {
        QSettings s("Seiche", "Seiche");
        s.remove("recentProjects");
        updateRecentProjectsMenu();
    });
}

void MainWindow::onExit() {
    close();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!confirmDiscardChanges("Save project before closing?")) {
        event->ignore();
        return;
    }
    if (simQueue_ && (simQueue_->isRunning() || simQueue_->queueSize() > 0)) {
        auto res = QMessageBox::question(this, "Simulation In Progress",
            "Simulations are still running or queued. Cancel them and close?",
            QMessageBox::Yes | QMessageBox::No);
        if (res != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        simQueue_->cancelAll();
    }
    if (simQueueWindow_) {
        simQueueWindow_->allowClose();
        simQueueWindow_->close();
    }
    event->accept();
}

void MainWindow::onImportRoom() {
    QString path = QFileDialog::getOpenFileName(this,
        "Import Room Model", defaultProjectDir(),
        "3D Models (*.stl *.obj);;STL files (*.stl);;OBJ files (*.obj);;All files (*.*)");
    if (path.isEmpty()) return;

    if (viewport_->loadModel(path)) {
        statusBar()->showMessage("Loaded: " + path);
    } else {
        QMessageBox::warning(this, "Error", "Failed to load 3D model: " + path);
    }
}

void MainWindow::onAddSourcePlacement() { togglePlacement(POINT_TYPE_SOURCE); }

void MainWindow::onAddListenerPlacement() { togglePlacement(POINT_TYPE_LISTENER); }

void MainWindow::togglePlacement(const char* pointType) {
    if (!viewport_->hasModel()) {
        statusBar()->showMessage("Load a 3D model first");
        return;
    }
    if (viewport_->placementMode() && viewport_->placementPointTypeForNew() == pointType)
        viewport_->setPlacementMode(false);
    else {
        viewport_->setPlacementPointTypeForNew(pointType);
        viewport_->setPlacementMode(true);
    }
    updatePlacementToolbar();
}

void MainWindow::onShowSimQueue() {
    simQueueWindow_->show();
    simQueueWindow_->raise();
    simQueueWindow_->activateWindow();
}

void MainWindow::onRender() {
    if (!viewport_->hasModel()) {
        QMessageBox::warning(this, "Error", "No 3D model loaded.");
        return;
    }

    auto [srcCount, lstCount] = viewport_->countSourcesAndListeners();
    if (srcCount == 0) {
        QMessageBox::warning(this, "Error", "No sound sources placed.\nPlace a point and set its type to Source.");
        return;
    }
    if (lstCount == 0) {
        QMessageBox::warning(this, "Error", "No listeners placed.\nPlace a point and set its type to Listener.");
        return;
    }

    std::string fallbackAudio = soundSourceFile_.toStdString();
    auto [sources, listeners] = viewport_->getSourcesAndListeners(fallbackAudio);

    QStringList missingAudio;
    for (auto& s : sources) {
        if (s.audioFile.empty())
            missingAudio << QString::fromStdString(s.name);
    }
    if (!missingAudio.isEmpty()) {
        QMessageBox::warning(this, "Error",
            QString("The following source(s) have no audio file assigned:\n  %1\n\n"
                    "Assign audio files to each source, or use Import Sound to set a default.")
            .arg(missingAudio.join(", ")));
        return;
    }

    // Show render options dialog for listener selection
    std::vector<RenderOptionsDialog::ListenerEntry> listenerEntries;
    for (auto& l : listeners)
        listenerEntries.push_back({l.name, true});

    RenderOptionsDialog renderDlg(listenerEntries, this);
    if (renderDlg.exec() != QDialog::Accepted)
        return;

    std::vector<int> selectedListeners = renderDlg.selectedListenerIndices();
    if (selectedListeners.empty()) {
        QMessageBox::warning(this, "Error", "No listeners selected for rendering.");
        return;
    }

    SceneManager simScene;
    for (auto& s : sources)
        simScene.addSoundSource(s.position, s.audioFile, s.volume, s.name);
    for (auto& l : listeners)
        simScene.addListener(l.position, l.name, l.orientation);

    QSettings settings("Seiche", "Seiche");

    SimulationWorker::Params params;
    params.scene = simScene;
    params.walls = viewport_->getWallsForAcoustic(
        settings.value("sim/absorption", DEFAULT_ENERGY_ABSORPTION).toFloat(),
        settings.value("sim/scattering", DEFAULT_SCATTERING).toFloat());
    params.roomCenter = viewport_->getScaledRoomCenter();
    params.modelVertices = viewport_->getScaledModelVertices();
    params.sampleRate = settings.value("audio/sampleRate", DEFAULT_SAMPLE_RATE).toInt();
    params.maxOrder = settings.value("sim/maxOrder", DEFAULT_MAX_ORDER).toInt();
    params.nRays = settings.value("sim/numRays", DEFAULT_N_RAYS).toInt();
    params.airAbsorption = settings.value("sim/airAbsorption", true).toBool();
    params.selectedListenerIndices = selectedListeners;
    params.method = renderDlg.selectedMethod();
    params.dgPolyOrder = renderDlg.dgPolynomialOrder();
    params.dgMaxFrequency = renderDlg.dgMaxFrequency();

    QString methodName = (params.method == SimMethod::DG_2D) ? "DG-2D"
                       : (params.method == SimMethod::DG_3D) ? "DG-3D"
                       : "Ray";
    QString desc = QString("%1: %2 src, %3 lst")
        .arg(methodName).arg(sources.size()).arg(selectedListeners.size());
    simQueue_->enqueue(params, desc);
    statusBar()->showMessage("Simulation queued: " + desc);
}

void MainWindow::onModelLoaded(const QString& filepath) {
    populateAssetsFromRenderer(filepath);
    propertyPanel_->setScaleValue(viewport_->scaleFactor());
    Vec3f dims = viewport_->getRealWorldDimensions();
    propertyPanel_->setDimensionText(
        QString("%1 x %2 x %3 m").arg(dims.x(), 0, 'f', 1)
                                   .arg(dims.y(), 0, 'f', 1)
                                   .arg(dims.z(), 0, 'f', 1));
    updateTitle();
}

void MainWindow::onPointSelected(int index) {
    propertyPanel_->setPropertyContext(PropertyPanel::Context::Point);
    propertyPanel_->setPointControlsEnabled(true);
    if (index >= 0 && index < static_cast<int>(viewport_->placedPoints().size())) {
        auto& pt = viewport_->placedPoints()[index];
        propertyPanel_->setPointDistanceValue(pt.distance);
        propertyPanel_->setPointType(QString::fromStdString(pt.pointType));
        propertyPanel_->setPointName(QString::fromStdString(pt.name));
        propertyPanel_->setPointVolume(pt.volume);
        QFileInfo fi(QString::fromStdString(pt.audioFile));
        propertyPanel_->setPointAudioFile(fi.fileName());

        bool isListener = (pt.pointType == POINT_TYPE_LISTENER);
        propertyPanel_->setOrientationControlsVisible(isListener);
        if (isListener)
            propertyPanel_->setPointOrientationYaw(pt.orientationYaw);
    }
}

void MainWindow::onPointDeselected() {
    propertyPanel_->setPointControlsEnabled(false);
    syncPropertyPanelContext();
}

void MainWindow::onSurfaceSelected(int index) {
    propertyPanel_->setPropertyContext(PropertyPanel::Context::Surface);
    propertyPanel_->setSurfaceControlsEnabled(true);
    auto mat = viewport_->getSurfaceMaterial(index);
    propertyPanel_->setMaterialName(mat ? QString::fromStdString(mat->name) : "");
    updateMaterialPreview(index);
}

void MainWindow::onSurfaceDeselected() {
    propertyPanel_->setSurfaceControlsEnabled(false);
    syncPropertyPanelContext();
}

void MainWindow::onPlacementModeChanged(bool) {
    updatePlacementToolbar();
}

void MainWindow::onScaleChanged(float factor) {
    propertyPanel_->setScaleValue(factor);
    Vec3f dims = viewport_->getRealWorldDimensions();
    propertyPanel_->setDimensionText(
        QString("%1 x %2 x %3 m").arg(dims.x(), 0, 'f', 1)
                                   .arg(dims.y(), 0, 'f', 1)
                                   .arg(dims.z(), 0, 'f', 1));
}

void MainWindow::updateTitle() {
    QString title = "Seiche";
    if (!currentProjectFile_.isEmpty()) {
        QFileInfo fi(currentProjectFile_);
        title += " - " + fi.fileName();
    }
    if (projectDirty_) title += " *";
    if (!soundSourceFile_.isEmpty()) {
        QFileInfo fi(soundSourceFile_);
        title += " [" + fi.fileName() + "]";
    }
    setWindowTitle(title);
}

QString MainWindow::defaultProjectDir() const {
    QSettings s("Seiche", "Seiche");
    return s.value("defaultProjectDir", "").toString();
}

void MainWindow::configureAutoSaveTimer() {
    QSettings s("Seiche", "Seiche");
    int minutes = s.value("autoSaveInterval", 0).toInt();
    if (minutes > 0) {
        autoSaveTimer_->start(minutes * 60 * 1000);
    } else {
        autoSaveTimer_->stop();
    }
}

void MainWindow::syncPropertyPanelContext() {
    if (viewport_->selectedSurfaceIndex() >= 0)
        propertyPanel_->setPropertyContext(PropertyPanel::Context::Surface);
    else if (viewport_->activePointIndex() >= 0)
        propertyPanel_->setPropertyContext(PropertyPanel::Context::Point);
    else
        propertyPanel_->setPropertyContext(PropertyPanel::Context::Room);
}

void MainWindow::refreshAssetsPointLists() {
    assetsPanel_->updatePointLists(viewport_->placedPoints(), viewport_->activePointIndex());
}

void MainWindow::updatePlacementToolbar() {
    bool pm = viewport_->placementMode();
    bool src = viewport_->placementPointTypeForNew() == POINT_TYPE_SOURCE;
    bottomToolbar_->setPlacementState(pm, src);
}

void MainWindow::populateAssetsFromRenderer(const QString& filepath) {
    QVector<AssetsPanel::SurfaceInfo> surfaces;
    for (int i = 0; i < static_cast<int>(viewport_->surfaces().size()); ++i)
        surfaces.append({QString("Surface %1").arg(i + 1), i});

    QFileInfo fi(filepath);
    assetsPanel_->addStlSurfaces(fi.baseName(), surfaces);
    assetsPanel_->restoreSurfaceTree(loadSurfaceGroups(fi.absoluteFilePath()));
    refreshAssetsPointLists();
}

void MainWindow::updateMaterialPreview(int surfIdx) {
    if (surfIdx != viewport_->selectedSurfaceIndex())
        return;
    if (!viewport_->getSurfaceMaterial(surfIdx)) {
        propertyPanel_->setMaterialPreview(QColor());
        return;
    }
    Color3i c = linearSurfaceColorToDisplay(viewport_->surfaceColors()[surfIdx]);
    propertyPanel_->setMaterialPreview(QColor(c[0], c[1], c[2]),
                                       loadSurfaceTextureThumbnail(viewport_, surfIdx));
}

} // namespace prs
