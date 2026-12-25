// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui/HelpDialog.h"
#include "ui/theme/Theme.h"

#include "LibraryStore.h"
#include "print/PdfExport.h"

#include <QMainWindow>
#include <QPageSize>

#include <array>
#include <memory>
#include <optional>

class QLabel;
class QLineEdit;
class QTabWidget;
class QMenu;
class QSplitter;
class QToolBar;
class QToolButton;
class QTreeWidget;

namespace tbh::app {

class Autosave;
class BomView;
class ProblemsPanel;
class PropertiesPanel;
class CanvasView;
class Document;
class Highlighter;
class LayoutEditor;
class PageWindow;
class SchematicView;
class SheetTabBar;
class SelectionModel;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // Help > About: version, offline note, licence, and the mode / data folder (portable.h).
    static QString aboutText();
    // The View menu's choices the printout follows (bundle diameters, layout wires), from
    // the saved settings.
    static void applyViewSettings(PdfExportOptions &options);
    explicit MainWindow(Theme *theme, QWidget *parent = nullptr);
    ~MainWindow() override;

    // The main window's pages. Each can go in a window of its own (Window menu), e.g. on
    // another screen; closing that window puts the page back in its tab.
    enum class Page { Schematic, Layout, Bom };
    void setPageInOwnWindow(Page page, bool own);
    // The page's own window, or nullptr while it is a tab.
    PageWindow *pageWindow(Page page) const { return m_pageWindows[size_t(page)].get(); }

    // Opens without prompting (used for command-line arguments).
    bool openFile(const QString &path);

protected:
    // Opens files the system hands to the app (double-clicking a .tbh file on macOS
    // sends a QFileOpenEvent instead of a command-line argument).
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void createMenus();
    void createDocks();

    void newFile();
    void openWithDialog();
    bool save();
    bool saveAs();
    bool saveTo(const QString &path);
    // Asks for a page size and file name, then writes the printable build package or the
    // cut list sheets alone.
    void exportPdf(PrintContent content = PrintContent::BuildPackage,
                   PdfExportOptions::Only only = PdfExportOptions::Only::Package);
    // Prints the build package or the cut list through the system print dialog.
    void printSheets(PrintContent content, PdfExportOptions::Only only = PdfExportOptions::Only::Package);
    // Phase 9 E: the sheet on screen (the layout, or the schematic sheet shown) alone.
    void exportCurrentSheet(PdfExportOptions::Only only);
    void printCurrentSheet(PdfExportOptions::Only only);
    // The view clicked last: the layout or the schematic.
    PdfExportOptions::Only currentSheetKind() const;
    QString currentSheetName(PdfExportOptions::Only only) const;
    // Page size picked for printing (and last used), in landscape.
    // Offers to save unsaved changes. Returns false if the user cancels.
    bool maybeSave();

    void addRecentFile(const QString &path);
    void rebuildRecentMenu();
    void refreshProjectTree();
    void showSelectionInProject(); // selects the selected connector in the project tree
    void updateTitle();
    void showAbout();
    void showSelectionStatus();
    void editLibrary();
    // Reads every parts library again (personal + Preferences folders, libraryStore::
    // loadLibraries()) and uses them merged. Warnings about skipped folders are shown, after
    // the window is up when `deferWarnings` (at startup).
    void reloadLibraries(bool deferWarnings = false);
    // #13: asks for a name and saves the schematic selection as an assembly in the library
    // under Preferences > Save my edits to; inserts one from any library or a .tbh file.
    void saveSelectionAsAssembly();
    void insertAssembly();
    void importKicadNetlist();
    void saveSelectionAsPremade(); // #16
    void showHelp(HelpDialog::Page page);
    // Offers unsaved work from sessions that ended unexpectedly. `quietIfNone` skips the
    // "nothing to recover" message (used at startup).
    void offerRecovery(bool quietIfNone);
    // The editor menu actions and zoom act on: the current tab, or in split view the canvas
    // that last had focus.
    bool layoutActive() const;
    CanvasView *currentCanvas() const;
    // Shows the schematic or layout editor (`m_schematic` or `m_layout`) in either view mode.
    void showEditor(QWidget *editor);
    // Puts the schematic and layout side by side (or stacked) in one tab, or back in their own tabs.
    void setSplitView(bool on);
    void setSplitStacked(bool stacked);
    // Gives the schematic and layout half of the split each.
    void equalizeSplit();
    // Outlines the toolbar and split view buttons. The colors come from the palette when
    // applied, so this runs again when the theme changes.
    void styleButtons();
    void syncToolbars();
    // Shows/hides, places and sizes the panels (and toolbars) as they were when the
    // application last closed; with Preferences > always show panels, shows all panels.
    void restorePanels();
    void savePanels();

    QWidget *pageWidget(Page page) const;
    QString pageTitle(Page page) const;
    // Back from its own window into its tab. `deferDelete`: delete the window later (it may
    // be in the middle of handling the event that asked for this).
    void returnPage(Page page, bool deferDelete);
    void insertPageTab(Page page);
    // The page the user is working in: the active page window's page, else the current tab
    // (the splitter in split view).
    QWidget *activePage() const;
    // Window menu: which pages are out, and per window the screen and full screen.
    void rebuildWindowMenu();
    // Which pages are in their own windows, where and how big, for the next start; restored
    // only when that screen is still connected.
    void savePageWindows();
    void restorePageWindows();

    Theme *m_theme;
    Document *m_document;
    // The parts libraries as last read (reloadLibraries()): the writable one is what Edit >
    // Parts Library edits and saves.
    libraryStore::LoadedLibraries m_libraries;
    SelectionModel *m_selection;
    SchematicView *m_schematic = nullptr;
    QWidget *m_schematicPage = nullptr; // sheet tabs + m_schematic
    SheetTabBar *m_sheetTabs = nullptr;
    LayoutEditor *m_layout = nullptr;
    BomView *m_bom = nullptr;
    ProblemsPanel *m_problems = nullptr; // refreshed when Preferences change what is checked
    Highlighter *m_highlighter = nullptr;
    Autosave *m_autosave = nullptr;
    QLabel *m_autosaveStatus = nullptr; // "Autosaved 12:03" in the status bar
    QTabWidget *m_tabs = nullptr;
    QSplitter *m_splitter = nullptr;
    QAction *m_splitAction = nullptr;
    QToolButton *m_splitButton = nullptr;
    CanvasView *m_lastCanvas = nullptr;
    QToolBar *m_schematicBar = nullptr;
    QToolBar *m_layoutBar = nullptr;
    QLineEdit *m_find = nullptr;
    QMenu *m_recentMenu = nullptr;
    QMenu *m_viewMenu = nullptr;
    QTreeWidget *m_projectTree = nullptr;
    PropertiesPanel *m_properties = nullptr;
    QString m_wireStatus; // the status bar text for the selected wire, see showSelectionStatus()
    QMenu *m_windowMenu = nullptr;
    std::array<QAction *, 3> m_pageActions{};
    std::array<std::unique_ptr<PageWindow>, 3> m_pageWindows;
};

} // namespace tbh::app
