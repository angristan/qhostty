#include "CommandPalette.h"
#include "GhosttyApp.h"
#include "GlobalShortcuts.h"
#include "InputCoordinates.h"
#include "InspectorWindow.h"
#include "MainWindow.h"
#include "QuickTerminal.h"
#include "TerminalTab.h"
#include "TerminalWidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDragEnterEvent>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QScopedPointer>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <QtTest>

#include <cstdlib>
#include <cstring>
#include <optional>

namespace {
struct EnumeratedBinding {
  int count = 0;
  ghostty_input_trigger_s trigger{};
  QString action;
};

bool captureGlobalBinding(void* userdata,
                          ghostty_input_trigger_s trigger,
                          const char* action,
                          uintptr_t actionLength) {
  auto* result = static_cast<EnumeratedBinding*>(userdata);
  ++result->count;
  result->trigger = trigger;
  result->action =
      QString::fromUtf8(action, static_cast<qsizetype>(actionLength));
  return true;
}

QStringList bindingActions(const QMenu* menu) {
  QStringList result;
  for (const QAction* action : menu->actions()) {
    if (action->data().isValid()) {
      result.append(action->data().toString());
    }
    if (action->menu() != nullptr) {
      result.append(bindingActions(action->menu()));
    }
  }
  return result;
}

ghostty_config_t configFromText(const QByteArray& contents) {
  QTemporaryFile file;
  if (!file.open() || file.write(contents) != contents.size() ||
      !file.flush()) {
    return nullptr;
  }

  ghostty_config_t config = ghostty_config_new();
  if (config == nullptr) {
    return nullptr;
  }
  const QByteArray path = file.fileName().toUtf8();
  ghostty_config_load_file(config, path.constData());
  ghostty_config_finalize(config);
  return config;
}
}  // namespace

class WindowActionsTest final : public QObject {
  Q_OBJECT

 private slots:
  void paintsFirstRowAtTop();
  void configuredWindowState();
  void cancelBulkClose();
  void consecutiveSplitCloses();
  void searchOverlay();
  void configurationErrors();
  void preservesBinaryClipboardData();
  void previewsMultilinePaste();
  void dropsLocalFiles();
  void routesTabAndSplitActions();
  void movingBackgroundTabPreservesFocus();
  void detachUsesOriginalTab_data();
  void detachUsesOriginalTab();
  void detachTabBinding();
  void independentWindowTitle();
  void promptWindowTitle();
  void resizeWindowRequest();
  void resizeOverlay();
  void splitAppearance();
  void halvesOnlyTheSplitPane();
  void splitHandleFadesOnHover();
  void dragPreservesSplitSurfaces();
  void visualTabOverview();
  void keepsFocusWhenBackgroundPaneCloses();
  void newTabPosition();
  void navigatesWithinSplitColumn();
  void zoomRequiresMultiplePanes();
  void routesTerminalStateActions();
  void backgroundBell();
  void calculatesQuickTerminalGeometry();
  void quickTerminalAutohide_data();
  void quickTerminalAutohide();
  void enumeratesGlobalBindings();
  void mapsMouseCoordinates();
  void keepsTabAsTerminalInput();
  void controlsTabBarVisibility();
};

void WindowActionsTest::cancelBulkClose() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* first = window.currentTab();
  window.addTab();
  window.addTab();
  auto* last = window.currentTab();
  auto* bar = window.findChild<QTabBar*>();
  QTRY_VERIFY(last->activeTerminal()->surface());
  QTRY_VERIFY(first->activeTerminal()->surface());
  QTRY_VERIFY(ghostty_surface_needs_confirm_quit(
      first->activeTerminal()->surface()));
  int prompts = 0;
  QTimer cancel;
  connect(&cancel, &QTimer::timeout, &window, [&] {
    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
      ++prompts;
      box->button(QMessageBox::Cancel)->click();
    }
  });
  cancel.start(10);
  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_CLOSE_TAB;
  action.action.close_tab_mode = GHOSTTY_ACTION_CLOSE_TAB_MODE_OTHER;
  QVERIFY(window.handleAction(last->activeTerminal(), action).value_or(false));
  QCOMPARE(bar->count(), 3);
  QCOMPARE(window.currentTab(), last);
  QCOMPARE(prompts, 1);
}

void WindowActionsTest::searchOverlay() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  window.activateWindow();
  auto* terminal = window.currentTab()->activeTerminal();
  QTRY_VERIFY(terminal->hasFocus());
  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_START_SEARCH;
  action.action.start_search.needle = "";
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* frame = terminal->findChild<QFrame*>("qhostty-search");
  QVERIFY(frame);
  auto* edit = frame->findChild<QLineEdit*>();
  auto* count = frame->findChild<QLabel*>();
  QVERIFY(edit && count);
  QTRY_VERIFY(edit->hasFocus());
  action.tag = GHOSTTY_ACTION_SEARCH_TOTAL;
  action.action.search_total.total = 10;
  QVERIFY(terminal->handleAction(action).value_or(false));
  action.tag = GHOSTTY_ACTION_SEARCH_SELECTED;
  action.action.search_selected.selected = 0;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(count->text(), QStringLiteral("1/10"));
  action.action.search_selected.selected = 9;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(count->text(), QStringLiteral("10/10"));
  window.resize(240, 300);
  QTRY_VERIFY(terminal->rect().contains(frame->geometry()));
  QVERIFY(edit->width() > 40);
  QApplication::clipboard()->setText(QStringLiteral("café"));
  QTest::keyClick(edit, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
  QCOMPARE(edit->text(), QStringLiteral("café"));
  QTest::keyClick(edit, Qt::Key_Escape);
  QTRY_VERIFY(terminal->hasFocus());
}

void WindowActionsTest::configuredWindowState() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const auto old = qgetenv("XDG_CONFIG_HOME");
  auto restore = qScopeGuard([&] {
    if (old.isNull()) {
      qunsetenv("XDG_CONFIG_HOME");
    } else {
      qputenv("XDG_CONFIG_HOME", old);
    }
  });
  qputenv("XDG_CONFIG_HOME", root.path().toUtf8());
  QVERIFY(QDir(root.path()).mkdir("ghostty"));
  QFile file(root.filePath("ghostty/config"));
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("maximize = true\nwindow-decoration = false\n");
  file.close();
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  QVERIFY(window.isMaximized());
  QVERIFY(window.windowFlags().testFlag(Qt::FramelessWindowHint));

  auto decorated = configFromText("window-decoration = auto\n");
  QVERIFY(decorated);
  window.applyConfig(decorated);
  ghostty_config_free(decorated);
  QVERIFY(!window.windowFlags().testFlag(Qt::FramelessWindowHint));
  QVERIFY(window.isMaximized());

  MainWindow quick(&ghostty, nullptr, nullptr, false,
                   MainWindow::Role::QuickTerminal);
  QVERIFY(!quick.isMaximized());
}

void WindowActionsTest::configurationErrors() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const auto old = qgetenv("XDG_CONFIG_HOME");
  auto restore = qScopeGuard([&] {
    if (old.isNull()) {
      qunsetenv("XDG_CONFIG_HOME");
    } else {
      qputenv("XDG_CONFIG_HOME", old);
    }
  });
  qputenv("XDG_CONFIG_HOME", root.path().toUtf8());
  QVERIFY(QDir(root.path()).mkdir("ghostty"));
  QFile file(root.filePath("ghostty/config"));
  auto write = [&](const QByteArray& contents) {
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(contents), contents.size());
    file.close();
  };
  write("unknown-setting = true\n");
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  auto* window = ghostty.createWindow();
  QTRY_VERIFY(window->findChild<QPlainTextEdit*>());
  auto* errors = window->findChild<QPlainTextEdit*>();
  QVERIFY(errors->isVisible());
  QVERIFY(errors->toPlainText().contains("unknown-setting"));
  write("another-setting = true\n");
  QVERIFY(ghostty.reloadConfig());
  QVERIFY(errors->toPlainText().contains("another-setting"));
  QVERIFY(!errors->toPlainText().contains("unknown-setting"));
  write("font-size = 12\n");
  for (auto* button : errors->window()->findChildren<QPushButton*>()) {
    if (button->isDefault()) {
      button->click();
      break;
    }
  }
  QVERIFY(!errors->isVisible());
}

void WindowActionsTest::paintsFirstRowAtTop() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  auto config = ghostty_surface_config_new();
  config.command = "printf '\\033[H\\033[48;2;255;0;0m\\033[2K\\033[0m'; exec cat";
  TerminalWidget terminal(&ghostty, nullptr, &config);
  terminal.resize(400, 200);
  terminal.show();
  QVERIFY(terminal.surface() != nullptr);
  auto redRow = [&]() {
    const QImage image = terminal.grab().toImage();
    for (int y = 0; y < image.height(); ++y) {
      const auto color = image.pixelColor(image.width() / 2, y);
      if (color.red() > 200 && color.green() < 50 && color.blue() < 50) {
        return y;
      }
    }
    return -1;
  };
  QTRY_VERIFY(redRow() >= 0);
  QVERIFY(redRow() < terminal.height() / 2);
}

void WindowActionsTest::preservesBinaryClipboardData() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalWidget terminal(&ghostty);
  const ghostty_clipboard_content_s item{"application/octet-stream", "a\0bc", 3};
  terminal.writeClipboard(GHOSTTY_CLIPBOARD_STANDARD, &item, 1, false);
  QCOMPARE(QApplication::clipboard()->mimeData()->data(item.mime),
           QByteArray("a\0b", 3));
}

void WindowActionsTest::dropsLocalFiles() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  auto config = ghostty_surface_config_new();
  config.command = "cat";
  TerminalWidget terminal(&ghostty, nullptr, &config);
  terminal.show();
  QVERIFY(terminal.surface() != nullptr);

  QMimeData mime;
  auto enter = [&](Qt::DropActions actions) {
    QDragEnterEvent event(QPoint(), actions, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&terminal, &event);
    return event.isAccepted();
  };
  const auto file = QUrl::fromLocalFile(QStringLiteral("/tmp/a b"));
  mime.setUrls({file, QUrl(QStringLiteral("https://example.org/file"))});
  QVERIFY(!enter(Qt::CopyAction));
  mime.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/a\nb"))});
  QVERIFY(!enter(Qt::CopyAction));
  mime.setUrls({file, QUrl::fromLocalFile(QStringLiteral("/tmp/it's $5;"))});
  QVERIFY(!enter(Qt::MoveAction));
  const auto encoded = mime.data(QStringLiteral("text/uri-list"));
  const auto urls = mime.urls();
  mime.clear();
  mime.setData(QStringLiteral("application/x-kde4-urilist"), encoded);
  QVERIFY(enter(Qt::CopyAction));
  mime.setUrls(urls);
  QVERIFY(enter(Qt::CopyAction | Qt::MoveAction));
  QDropEvent drop({}, Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton,
                  Qt::NoModifier);
  QApplication::sendEvent(&terminal, &drop);
  QVERIFY(drop.isAccepted());
  QCOMPARE(drop.dropAction(), Qt::CopyAction);

  auto contents = [&]() {
    ghostty_selection_s viewport{};
    viewport.top_left.tag = viewport.bottom_right.tag = GHOSTTY_POINT_VIEWPORT;
    viewport.top_left.coord = GHOSTTY_POINT_COORD_TOP_LEFT;
    viewport.bottom_right.coord = GHOSTTY_POINT_COORD_BOTTOM_RIGHT;
    ghostty_text_s text{};
    if (!ghostty_surface_read_text(terminal.surface(), viewport, &text)) {
      return QByteArray();
    }
    const QByteArray bytes(text.text, text.text_len);
    ghostty_surface_free_text(terminal.surface(), &text);
    return bytes.trimmed();
  };
  QTRY_COMPARE(contents(), QByteArray("'/tmp/a b' '/tmp/it'\\''s $5;'"));
}

void WindowActionsTest::previewsMultilinePaste() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  auto config = ghostty_surface_config_new();
  config.command = "cat";
  TerminalWidget terminal(&ghostty, nullptr, &config);
  terminal.show();
  QVERIFY(terminal.surface() != nullptr);
  const QString text = QStringLiteral("sample line\n").repeated(50) +
                       QStringLiteral("<b>last line</b>");
  QApplication::clipboard()->setText(text);

  QString preview;
  int result = -1;
  QTimer::singleShot(0, &terminal, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (!dialog) {
      return;
    }
    if (auto* edit = dialog->findChild<QPlainTextEdit*>()) {
      preview = edit->toPlainText();
    }
    QTest::keyClick(dialog, Qt::Key_Return);
    result = dialog->result();
    if (dialog->isVisible()) {
      dialog->reject();
      result = -1;
    }
  });
  QVERIFY(terminal.runBindingAction(QStringLiteral("paste_from_clipboard")));
  QCOMPARE(preview, text);
  QCOMPARE(result, int(QDialog::Rejected));
}

void WindowActionsTest::movingBackgroundTabPreservesFocus() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  auto* first = window.currentTab();
  window.addTab();
  window.addTab();
  auto* selected = window.currentTab();
  window.show();
  window.activateWindow();
  QTRY_VERIFY(selected->activeTerminal()->hasFocus());

  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_MOVE_TAB;
  action.action.move_tab.amount = 1;
  QVERIFY(window.handleAction(first->activeTerminal(), action).value_or(false));
  auto* stack = window.findChild<QStackedWidget*>();
  QVERIFY(stack);
  QCOMPARE(stack->indexOf(first), 1);
  QCOMPARE(window.currentTab(), selected);
  QVERIFY(selected->activeTerminal()->hasFocus());
}

void WindowActionsTest::detachUsesOriginalTab_data() {
  QTest::addColumn<int>("closing");
  QTest::newRow("earlier tab closes") << 0;
  QTest::newRow("target closes") << 1;
}

void WindowActionsTest::detachUsesOriginalTab() {
  QFETCH(int, closing);
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.addTab();
  QPointer<TerminalTab> target = window.currentTab();
  window.addTab();
  auto* last = window.currentTab();
  window.show();
  auto* bar = window.findChild<QTabBar*>();
  QVERIFY(bar);
  QTimer::singleShot(0, &window, [=] {
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    QVERIFY(menu);
    bar->tabCloseRequested(closing);
    menu->setActiveAction(menu->actions().first());
    QTest::keyClick(menu, Qt::Key_Return);
  });
  bar->customContextMenuRequested(bar->tabRect(1).center());
  QTRY_VERIFY(bar->count() < 3);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QScopedPointer<QWidget> detached;
  for (auto* tab : {target.data(), last}) {
    if (tab && tab->window() != &window) {
      detached.reset(tab->window());
    }
  }
  QCOMPARE(last->window(), &window);
  QCOMPARE(bar->count(), closing == 0 ? 1 : 2);
  if (closing == 0) {
    QVERIFY(target && target->window() != &window);
  }
}

void WindowActionsTest::detachTabBinding() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* first = window.currentTab();
  auto* terminal = first->activeTerminal();
  const auto detach = QStringLiteral("move_tab_to_new_window");
  QVERIFY(terminal->surface());
  QVERIFY(!terminal->runBindingAction(detach));
  window.addTab();
  auto* second = window.currentTab();
  QVERIFY(terminal->runBindingAction(detach));
  QVERIFY(first->window() != &window);
  QScopedPointer<QWidget> detached(first->window());
  QCOMPARE(window.currentTab(), second);
  QCOMPARE(first->activeTerminal(), terminal);
  QVERIFY(!terminal->runBindingAction(detach));
}

void WindowActionsTest::independentWindowTitle() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* first = window.currentTab();
  auto* terminal = first->activeTerminal();
  QVERIFY(terminal->runBindingAction(QStringLiteral("set_window_title:Workspace")));
  QVERIFY(terminal->runBindingAction(QStringLiteral("set_tab_title:Project")));
  QCOMPARE(first->title(), QStringLiteral("Project"));
  QCOMPARE(window.windowTitle(), QStringLiteral("Workspace"));
  window.addTab();
  QCOMPARE(window.windowTitle(), QStringLiteral("Workspace"));
  QVERIFY(terminal->runBindingAction(QStringLiteral("set_window_title:")));
  QCOMPARE(window.windowTitle(), window.currentTab()->title());
  window.findChild<QTabBar*>()->setCurrentIndex(0);
  QCOMPARE(window.windowTitle(), QStringLiteral("Project"));
}

void WindowActionsTest::promptWindowTitle() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* terminal = window.currentTab()->activeTerminal();
  terminal->setTitle(QStringLiteral("Shell"));
  QTimer::singleShot(0, &window, [] {
    auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    dialog->setTextValue(QStringLiteral("Workspace"));
    dialog->accept();
  });
  QVERIFY(terminal->runBindingAction(QStringLiteral("prompt_window_title")));
  QCOMPARE(window.windowTitle(), QStringLiteral("Workspace"));
  QCOMPARE(terminal->title(), QStringLiteral("Shell"));
}

void WindowActionsTest::resizeWindowRequest() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* tab = window.currentTab();
  auto* terminal = tab->activeTerminal();
  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_RESIZE_WINDOW;
  action.action.resize_window = {640, 380};
  QVERIFY(window.handleAction(terminal, action).value_or(false));
  QCOMPARE(terminal->contentsRect().size(), QSize(640, 380));
  action.action.resize_window = {0, 420};
  QVERIFY(window.handleAction(terminal, action).value_or(false));
  QCOMPARE(terminal->contentsRect().size(), QSize(640, 420));
  const QSize original = window.size();
  action.action.resize_window = {800, 600};
  QVERIFY(tab->newSplit(terminal, GHOSTTY_SPLIT_DIRECTION_RIGHT));
  QCOMPARE(window.handleAction(terminal, action), std::optional<bool>(false));
  window.addTab();
  auto* other = window.currentTab()->activeTerminal();
  QCOMPARE(window.handleAction(other, action), std::optional<bool>(false));
  QCOMPARE(window.size(), original);
}

void WindowActionsTest::resizeOverlay() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalWidget terminal(&ghostty);
  terminal.resize(640, 380);
  auto* label = terminal.findChild<QLabel*>(QStringLiteral("qhostty-resize"));
  QVERIFY(label);
  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
  auto apply = [&](const QByteArray& config) {
    auto value = configFromText(config);
    QVERIFY(value);
    action.action.config_change.config = value;
    QVERIFY(terminal.handleAction(action).value_or(false));
    ghostty_config_free(value);
  };
  apply("resize-overlay = always\n");
  terminal.show();
  QVERIFY(label->isVisible());
  apply("resize-overlay-position = bottom-right\n"
        "resize-overlay-duration = 250ms\n");
  terminal.resize(700, 420);
  QVERIFY(label->isVisible());
  const auto grid = ghostty_surface_size(terminal.surface());
  QCOMPARE(label->text(), QStringLiteral("%1 x %2").arg(grid.columns).arg(grid.rows));
  QCOMPARE(label->geometry().bottomRight(), terminal.contentsRect().bottomRight());
  QTRY_VERIFY(label->isHidden());
  apply("resize-overlay = never\n");
  terminal.resize(720, 440);
  QVERIFY(label->isHidden());
}

void WindowActionsTest::consecutiveSplitCloses() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(800, 500);
  tab.show();
  tab.activateWindow();
  auto* left = tab.activeTerminal();
  auto* right = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  auto* bottom = tab.newSplit(right, GHOSTTY_SPLIT_DIRECTION_DOWN);
  QTRY_VERIFY(bottom->hasFocus());
  auto config = configFromText("confirm-close-surface = false\n");
  QVERIFY(config);
  const auto cleanup = qScopeGuard([&] {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    ghostty_config_free(config);
  });
  for (auto* pane : tab.terminals()) {
    QTRY_VERIFY(pane->surface());
    ghostty_surface_update_config(pane->surface(), config);
  }

  // Both shortcuts can arrive in the same Wayland event batch.
  QVERIFY(tab.activeTerminal()->runBindingAction("close_surface"));
  QVERIFY(tab.activeTerminal()->runBindingAction("close_surface"));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
  QCOMPARE(tab.terminals().size(), 1);
  QCOMPARE(tab.activeTerminal(), left);
  QVERIFY(left->hasFocus());
}

void WindowActionsTest::splitAppearance() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(800, 500);
  tab.show();
  tab.activateWindow();
  auto* left = tab.activeTerminal();
  auto* shade = left->findChild<QWidget*>("qhostty-split-shade");
  QVERIFY(shade && shade->isHidden());
  auto* right = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(right->hasFocus());
  auto apply = [left](const QByteArray& text) {
    auto config = configFromText(text);
    QVERIFY(config);
    ghostty_action_s change{};
    change.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
    change.action.config_change.config = config;
    QVERIFY(left->handleAction(change).value_or(false));
    ghostty_config_free(config);
  };
  apply("unfocused-split-opacity = 0.2\nunfocused-split-fill = #ff0000\n"
        "split-divider-color = #00ff00\n");
  QTRY_VERIFY(shade->isVisible());
  QVERIFY(shade->testAttribute(Qt::WA_TransparentForMouseEvents));
  QCOMPARE(shade->palette().color(QPalette::Window), QColor(255, 0, 0, 204));
  QVERIFY(tab.present(left));
  QTRY_VERIFY(shade->isHidden());
  QVERIFY(tab.present(right));
  QTRY_VERIFY(shade->isVisible());
  apply("unfocused-split-opacity = 1\n");
  QVERIFY(shade->isHidden());
  apply("background = #123456\n");
  QCOMPARE(shade->palette().color(QPalette::Window).name(), QString("#123456"));
  QVERIFY(tab.closeSurface(right));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QVERIFY(shade->isHidden());
}

void WindowActionsTest::halvesOnlyTheSplitPane() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(1000, 600);
  tab.show();
  auto* left = tab.activeTerminal();
  // The realized source already has a size limit; the new pane does not.
  left->setMinimumSize(100, 50);
  auto* right = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(qAbs(left->width() - right->width()) <= 1);
  const int leftWidth = left->width();
  auto* middle = tab.newSplit(right, GHOSTTY_SPLIT_DIRECTION_LEFT);
  QTRY_COMPARE(left->width(), leftWidth);
  QTRY_VERIFY(qAbs(middle->width() - right->width()) <= 1);
  middle->setMinimumHeight(50);
  auto* bottom = tab.newSplit(middle, GHOSTTY_SPLIT_DIRECTION_DOWN);
  QTRY_VERIFY(qAbs(middle->height() - bottom->height()) <= 1);
  QCOMPARE(left->width(), leftWidth);

  tab.equalizeSplits();
  QTRY_VERIFY(qAbs(left->width() - middle->width()) <= 1);
  QTRY_VERIFY(qAbs(left->width() - right->width()) <= 1);
}

void WindowActionsTest::splitHandleFadesOnHover() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(900, 600);
  tab.show();
  auto* left = tab.activeTerminal();
  tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  auto* handle = left->findChild<QWidget*>("qhostty-split-handle");
  QVERIFY(handle);
  QTRY_VERIFY(handle->isVisible());
  auto painted = [handle] {
    QImage image(handle->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    handle->render(&image, {}, {}, {});
    return image.pixelColor(5, 5).alpha();
  };
  QTest::mouseMove(left);
  QTRY_COMPARE(painted(), 0);
  QTest::mouseMove(handle);
  QTRY_VERIFY(painted() > 0);
  QTest::mouseMove(left);
  QTRY_COMPARE(painted(), 0);
}

void WindowActionsTest::dragPreservesSplitSurfaces() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(900, 600);
  tab.show();
  tab.activateWindow();
  auto* left = tab.activeTerminal();
  auto* handle = left->findChild<QWidget*>("qhostty-split-handle");
  QVERIFY(handle);
  QVERIFY(!handle->isVisible());
  auto* right = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(handle->isVisible() && right->hasFocus());
  const auto leftSurface = left->surface();
  const auto rightSurface = right->surface();
  QVERIFY(leftSurface && rightSurface);
  auto drag = [&](QPoint destination) {
    QTest::mousePress(handle, Qt::LeftButton);
    const QPoint end = handle->mapFromGlobal(right->mapToGlobal(destination));
    QTest::mouseMove(handle, end);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, end);
  };
  drag(QPoint(right->width() / 2, right->height() - 10));
  QTRY_VERIFY(left->width() == tab.width() && left->y() > right->y());
  drag(QPoint(10, right->height() / 2));
  QTRY_VERIFY(left->height() == tab.height() && left->x() < right->x());
  QCOMPARE(tab.terminals().size(), 2);
  QCOMPARE(left->surface(), leftSurface);
  QCOMPARE(right->surface(), rightSurface);
  QTRY_VERIFY(right->hasFocus());
  auto configure = [left](const QByteArray& text) {
    auto config = configFromText(text);
    QVERIFY(config);
    ghostty_action_s action{};
    action.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
    action.action.config_change.config = config;
    QVERIFY(left->handleAction(action).value_or(false));
    ghostty_config_free(config);
  };
  configure("drag-handle = never\n");
  QVERIFY(!handle->isVisible());
  configure("drag-handle = auto\n");
  QVERIFY(handle->isVisible());
  QVERIFY(tab.closeSurface(right));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QTRY_VERIFY(left->isVisible());
  QTRY_VERIFY(!handle->isVisible());
  configure("drag-handle = always\n");
  QVERIFY(handle->isVisible());
}

void WindowActionsTest::visualTabOverview() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  window.activateWindow();
  auto* first = window.currentTab();
  window.addTab();
  auto* second = window.currentTab();
  QTRY_VERIFY(second->activeTerminal()->hasFocus());
  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_TOGGLE_TAB_OVERVIEW;
  // Don't block the test if the action opens a synchronous popup menu.
  QTimer::singleShot(0, &window, [] {
    if (auto* popup = QApplication::activePopupWidget()) popup->close();
  });
  QVERIFY(window.handleAction(second->activeTerminal(), action).value_or(false));
  auto* grid = window.findChild<QListWidget*>("qhostty-tab-overview");
  QVERIFY(grid && grid->isVisible());
  QCOMPARE(grid->count(), 2);
  QCOMPARE(grid->currentRow(), 1);
  QVERIFY(!grid->item(0)->icon().isNull());
  QTest::keyClick(grid, Qt::Key_Left);
  QTest::keyClick(grid, Qt::Key_Return);
  QTRY_COMPARE(window.currentTab(), first);
  QTRY_VERIFY(first->activeTerminal()->hasFocus());
  QVERIFY(window.handleAction(first->activeTerminal(), action).value_or(false));
  QTest::keyClick(grid, Qt::Key_Right);
  QTest::keyClick(grid, Qt::Key_Escape);
  QVERIFY(!grid->isVisible());
  QCOMPARE(window.currentTab(), first);
  QTRY_VERIFY(first->activeTerminal()->hasFocus());
  QVERIFY(window.handleAction(first->activeTerminal(), action).value_or(false));
  QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier,
                    grid->visualItemRect(grid->item(1)).center());
  QTRY_COMPARE(window.currentTab(), second);
  QVERIFY(window.handleAction(second->activeTerminal(), action).value_or(false));
  // The shell may already be running when we close its background tab.
  QTimer::singleShot(0, &window, [] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (box) {
      box->button(QMessageBox::Close)->click();
    }
  });
  QVERIFY(first->closeSurface(first->activeTerminal()));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(window.findChild<QTabBar*>()->count(), 1);
  QVERIFY(!grid->isVisible());
  QCOMPARE(window.currentTab(), second);
  QTRY_VERIFY(second->activeTerminal()->hasFocus());
}

void WindowActionsTest::keepsFocusWhenBackgroundPaneCloses() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.show();
  tab.activateWindow();
  auto* left = tab.activeTerminal();
  auto* middle = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  auto* right = tab.newSplit(middle, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QVERIFY(tab.present(left));
  QTRY_VERIFY(left->hasFocus());
  QVERIFY(tab.closeSurface(middle));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(tab.activeTerminal(), left);
  QVERIFY(left->hasFocus());
  QVERIFY(tab.toggleZoom());
  QVERIFY(tab.closeSurface(right));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCOMPARE(tab.activeTerminal(), left);
  QTRY_VERIFY(left->isVisible() && left->hasFocus());
  auto* next = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(left->isVisible() && next->isVisible());
}

void WindowActionsTest::newTabPosition() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  auto* bar = window.findChild<QTabBar*>();
  QVERIFY(bar);
  window.addTab();
  auto* second = window.currentTab();
  bar->setCurrentIndex(0);
  QCOMPARE(window.addTab(), 1);
  bar->setCurrentIndex(2);
  QCOMPARE(window.currentTab(), second);

  auto config = configFromText("window-new-tab-position = end\n");
  QVERIFY(config);
  window.applyConfig(config);
  ghostty_config_free(config);
  bar->setCurrentIndex(0);
  QCOMPARE(window.addTab(), 3);
  QCOMPARE(bar->currentIndex(), 3);
}

void WindowActionsTest::navigatesWithinSplitColumn() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.resize(1000, 600);
  tab.show();
  auto* left = tab.activeTerminal();
  auto* top = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  auto* bottom = tab.newSplit(top, GHOSTTY_SPLIT_DIRECTION_DOWN);
  QTRY_VERIFY(bottom->isVisible() && bottom->y() > 0);
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_UP));
  QCOMPARE(tab.activeTerminal(), top);
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_DOWN));
  QCOMPARE(tab.activeTerminal(), bottom);
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_LEFT));
  QCOMPARE(tab.activeTerminal(), left);
  QVERIFY(!tab.focusSplit(GHOSTTY_GOTO_SPLIT_UP));
  QVERIFY(tab.toggleZoom());
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_NEXT));
  QVERIFY(left->isVisible() && top->isVisible() && bottom->isVisible());
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_PREVIOUS));
  QCOMPARE(tab.activeTerminal(), left);

  auto config = configFromText("split-preserve-zoom = navigation\n");
  QVERIFY(config);
  ghostty_action_s change{};
  change.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
  change.action.config_change.config = config;
  QVERIFY(left->handleAction(change).value_or(false));
  ghostty_config_free(config);
  QVERIFY(tab.toggleZoom());
  QTRY_VERIFY(left->width() == tab.width());
  QVERIFY(!tab.focusSplit(GHOSTTY_GOTO_SPLIT_LEFT));
  QVERIFY(top->isHidden() && bottom->isHidden());
  QVERIFY(tab.focusSplit(GHOSTTY_GOTO_SPLIT_RIGHT));
  QVERIFY(tab.activeTerminal() != left);
  QVERIFY(left->isHidden());
}

void WindowActionsTest::zoomRequiresMultiplePanes() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  auto* tab = window.currentTab();
  auto* left = tab->activeTerminal();
  ghostty_action_s zoom{};
  zoom.tag = GHOSTTY_ACTION_TOGGLE_SPLIT_ZOOM;
  QVERIFY(!window.handleAction(left, zoom).value());
  auto* right = tab->newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(left->isVisible() && right->isVisible());
  QVERIFY(window.handleAction(right, zoom).value());
  QVERIFY(left->isHidden());
  QVERIFY(tab->closeSurface(right));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  auto* next = tab->newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(left->isVisible() && next->isVisible());
}

void WindowActionsTest::controlsTabBarVisibility() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  auto* tabBar = window.findChild<QTabBar*>(QStringLiteral("qhostty-tabs"));
  QVERIFY(tabBar != nullptr);

  ghostty_config_t config = configFromText("window-show-tab-bar = auto\n");
  QVERIFY(config != nullptr);
  window.applyConfig(config);
  ghostty_config_free(config);
  QVERIFY(tabBar->isHidden());

  window.addTab();
  QVERIFY(!tabBar->isHidden());

  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_CLOSE_TAB;
  QVERIFY(window.handleAction(window.currentTab()->activeTerminal(), action)
              .value_or(false));
  QCOMPARE(tabBar->count(), 1);
  QVERIFY(tabBar->isHidden());

  config = configFromText("window-show-tab-bar = always\n");
  QVERIFY(config != nullptr);
  action = {};
  action.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
  action.action.config_change.config = config;
  QVERIFY(window.currentTab()->activeTerminal()->handleAction(action).value_or(
      false));
  ghostty_config_free(config);
  QVERIFY(!tabBar->isHidden());

  window.addTab();
  QCOMPARE(tabBar->count(), 2);
  config = configFromText("window-show-tab-bar = never\n");
  QVERIFY(config != nullptr);
  action.action.config_change.config = config;
  QVERIFY(window.currentTab()->activeTerminal()->handleAction(action).value_or(
      false));
  ghostty_config_free(config);
  QVERIFY(tabBar->isHidden());
}

void WindowActionsTest::keepsTabAsTerminalInput() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  window.show();
  window.activateWindow();
  TerminalWidget* terminal = window.currentTab()->activeTerminal();
  QVERIFY(terminal != nullptr);
  terminal->setFocus();
  QTRY_VERIFY(terminal->hasFocus());
  QTest::keyClick(terminal, Qt::Key_Tab);
  QCOMPARE(QApplication::focusWidget(), terminal);
}

void WindowActionsTest::mapsMouseCoordinates() {
  const QPointF logicalPosition(37.25, 81.5);
  QCOMPARE(ghosttySurfaceMousePosition(logicalPosition, 1.0), logicalPosition);
  QCOMPARE(ghosttySurfaceMousePosition(logicalPosition, 1.5), logicalPosition);
  QCOMPARE(ghosttySurfaceMousePosition(logicalPosition, 2.0), logicalPosition);
}

void WindowActionsTest::enumeratesGlobalBindings() {
  QTemporaryFile file;
  QVERIFY(file.open());
  QCOMPARE(file.write("keybind = global:ctrl+shift+g=toggle_quick_terminal\n"),
           52);
  QVERIFY(file.flush());

  ghostty_config_t config = ghostty_config_new();
  QVERIFY(config != nullptr);
  const QByteArray path = file.fileName().toUtf8();
  ghostty_config_load_file(config, path.constData());
  ghostty_config_finalize(config);

  EnumeratedBinding binding;
  ghostty_config_enumerate_global_keybinds(config, &binding,
                                           &captureGlobalBinding);
  QCOMPARE(binding.count, 1);
  QCOMPARE(binding.action, QStringLiteral("toggle_quick_terminal"));
  QCOMPARE(binding.trigger.tag, GHOSTTY_TRIGGER_UNICODE);
  QCOMPARE(binding.trigger.key.unicode, static_cast<uint32_t>('g'));
  QVERIFY(binding.trigger.mods & GHOSTTY_MODS_CTRL);
  QVERIFY(binding.trigger.mods & GHOSTTY_MODS_SHIFT);
  QCOMPARE(GlobalShortcuts::sequenceForTrigger(binding.trigger),
           QKeySequence(QKeyCombination(Qt::ControlModifier | Qt::ShiftModifier,
                                        Qt::Key_G)));
  ghostty_config_free(config);
}

void WindowActionsTest::quickTerminalAutohide_data() {
  QTest::addColumn<bool>("autohide");
  QTest::newRow("enabled") << true;
  QTest::newRow("disabled") << false;
}

void WindowActionsTest::quickTerminalAutohide() {
  QFETCH(bool, autohide);
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  QWidget other;
  other.show();
  MainWindow quick(&ghostty, nullptr, nullptr, true,
                   MainWindow::Role::QuickTerminal);
  QuickTerminalSettings settings;
  settings.autohide = autohide;
  showQuickTerminal(&quick, settings);
  QTRY_VERIFY(quick.isActiveWindow());

  QDialog dialog(&quick);
  dialog.show();
  dialog.activateWindow();
  QTRY_VERIFY(dialog.isActiveWindow());
  QTest::qWait(150);
  QVERIFY(quick.isVisible());

  other.activateWindow();
  QTRY_VERIFY(other.isActiveWindow());
  if (autohide) {
    QTRY_VERIFY(!quick.isVisible());
  } else {
    QTest::qWait(150);
    QVERIFY(quick.isVisible());
  }
}

void WindowActionsTest::calculatesQuickTerminalGeometry() {
  QuickTerminalSettings settings;
  const QRect landscape(100, 50, 1920, 1080);
  QCOMPARE(settings.geometry(landscape), QRect(100, 50, 1920, 400));

  settings.position = QuickTerminalSettings::Position::Left;
  QCOMPARE(settings.geometry(landscape), QRect(100, 50, 400, 1080));

  settings.position = QuickTerminalSettings::Position::Top;
  settings.size.primary.tag = GHOSTTY_QUICK_TERMINAL_SIZE_PERCENTAGE;
  settings.size.primary.value.percentage = 50;
  settings.size.secondary.tag = GHOSTTY_QUICK_TERMINAL_SIZE_PIXELS;
  settings.size.secondary.value.pixels = 800;
  QCOMPARE(settings.geometry(landscape), QRect(660, 50, 800, 540));

  settings = {};
  settings.position = QuickTerminalSettings::Position::Center;
  QCOMPARE(settings.geometry(QRect(0, 0, 1080, 1920)),
           QRect(340, 560, 400, 800));
}

void WindowActionsTest::backgroundBell() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  TerminalTab tab(&ghostty);
  tab.setTitleOverride(QStringLiteral("Project"));
  tab.show();
  tab.activateWindow();
  auto* left = tab.activeTerminal();
  auto* right = tab.newSplit(left, GHOSTTY_SPLIT_DIRECTION_RIGHT);
  QTRY_VERIFY(right->hasFocus());

  ghostty_action_s bell{};
  bell.tag = GHOSTTY_ACTION_RING_BELL;
  QVERIFY(right->handleAction(bell).value_or(false));
  QCOMPARE(tab.title(), QStringLiteral("Project"));
  auto config = configFromText("bell-features = title,border,no-system\n");
  QVERIFY(config);
  ghostty_action_s change{};
  change.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
  change.action.config_change.config = config;
  QVERIFY(left->handleAction(change).value_or(false));
  ghostty_config_free(config);
  QVERIFY(left->handleAction(bell).value_or(false));
  auto* border = left->findChild<QFrame*>(QStringLiteral("qhostty-bell-border"));
  QVERIFY(border && border->isVisible());
  QCOMPARE(tab.title(), QStringLiteral("🔔 Project"));
  QVERIFY(tab.present(left));
  QTRY_VERIFY(border->isHidden());
  QCOMPARE(tab.title(), QStringLiteral("Project"));

  config = configFromText("bell-features = no-title,no-border\n");
  QVERIFY(config);
  change.action.config_change.config = config;
  QVERIFY(right->handleAction(change).value_or(false));
  ghostty_config_free(config);
  QVERIFY(right->handleAction(bell).value_or(false));
  QCOMPARE(tab.title(), QStringLiteral("Project"));
}

void WindowActionsTest::routesTerminalStateActions() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());
  MainWindow window(&ghostty);
  TerminalWidget* terminal = window.currentTab()->activeTerminal();
  QVERIFY(terminal != nullptr);

  ghostty_action_s action{};
  ghostty_config_t previousConfig = terminal->config();
  action.tag = GHOSTTY_ACTION_CONFIG_CHANGE;
  action.action.config_change.config = ghostty.config();
  QVERIFY(terminal->handleAction(action).value_or(false));
  QVERIFY(terminal->config() != nullptr);
  QVERIFY(terminal->config() != previousConfig);

  action = {};
  action.tag = GHOSTTY_ACTION_READONLY;
  action.action.readonly = GHOSTTY_READONLY_ON;
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* readonly =
      terminal->findChild<QLabel*>(QStringLiteral("qhostty-readonly"));
  QVERIFY(readonly != nullptr);
  QVERIFY(!readonly->isHidden());

  action = {};
  action.tag = GHOSTTY_ACTION_SCROLLBAR;
  action.action.scrollbar = {100, 20, 10};
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* scrollbar =
      terminal->findChild<QScrollBar*>(QStringLiteral("qhostty-scrollbar"));
  QVERIFY(scrollbar != nullptr);
  QVERIFY(!scrollbar->isHidden());
  QCOMPARE(scrollbar->value(), 20);
  QVERIFY(scrollbar->width() > 0);
  QCOMPARE(terminal->contentsRect().right() + 1, scrollbar->x());
  action.action.scrollbar = {10, 0, 10};
  QVERIFY(terminal->handleAction(action).value_or(false));
  QVERIFY(scrollbar->isHidden());
  QCOMPARE(terminal->contentsRect(), terminal->rect());

  action = {};
  action.tag = GHOSTTY_ACTION_KEY_SEQUENCE;
  action.action.key_sequence.active = true;
  action.action.key_sequence.trigger.tag = GHOSTTY_TRIGGER_UNICODE;
  action.action.key_sequence.trigger.key.unicode = 'g';
  action.action.key_sequence.trigger.mods = GHOSTTY_MODS_CTRL;
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* keyState =
      terminal->findChild<QLabel*>(QStringLiteral("qhostty-key-state"));
  QVERIFY(keyState != nullptr);
  QVERIFY(!keyState->isHidden());
  QVERIFY(keyState->text().contains(QStringLiteral("Ctrl+g")));

  action = {};
  action.tag = GHOSTTY_ACTION_PROGRESS_REPORT;
  action.action.progress_report.state = GHOSTTY_PROGRESS_STATE_SET;
  action.action.progress_report.progress = 42;
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* progress =
      terminal->findChild<QProgressBar*>(QStringLiteral("qhostty-progress"));
  QVERIFY(progress != nullptr);
  bool progressEnabled = true;
  ghostty_config_get(ghostty.config(), &progressEnabled, "progress-style",
                     std::strlen("progress-style"));
  QCOMPARE(!progress->isHidden(), progressEnabled);
  if (progressEnabled) {
    QCOMPARE(progress->value(), 42);
  }

  action = {};
  action.tag = GHOSTTY_ACTION_INSPECTOR;
  action.action.inspector = GHOSTTY_INSPECTOR_SHOW;
  QVERIFY(terminal->handleAction(action).value_or(false));
  auto* inspector = window.findChild<InspectorWindow*>();
  QVERIFY(inspector != nullptr);
  action.action.inspector = GHOSTTY_INSPECTOR_HIDE;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QVERIFY(inspector->isHidden());

  auto* contextMenu = terminal->findChild<QMenu*>(
      QStringLiteral("qhostty-context-menu"), Qt::FindDirectChildrenOnly);
  QVERIFY(contextMenu != nullptr);
  QCOMPARE(
      bindingActions(contextMenu),
      QStringList(
          {QStringLiteral("copy_to_clipboard"),
           QStringLiteral("paste_from_clipboard"),
           QStringLiteral("clear_screen"), QStringLiteral("reset"),
           QStringLiteral("prompt_surface_title"),
           QStringLiteral("new_split:up"), QStringLiteral("new_split:down"),
           QStringLiteral("new_split:left"), QStringLiteral("new_split:right"),
           QStringLiteral("close_surface"), QStringLiteral("prompt_tab_title"),
           QStringLiteral("new_tab"), QStringLiteral("close_tab"),
           QStringLiteral("new_window"), QStringLiteral("close_window"),
           QStringLiteral("open_config"), QStringLiteral("reload_config")}));
  auto* notifyNext = terminal->findChild<QAction*>(
      QStringLiteral("qhostty-notify-next-command"));
  QVERIFY(notifyNext != nullptr);
  QVERIFY(notifyNext->isCheckable());
  notifyNext->setChecked(true);
  action = {};
  action.tag = GHOSTTY_ACTION_COMMAND_FINISHED;
  action.action.command_finished = {-1, 0};
  QVERIFY(terminal->handleAction(action).value_or(false));
  QVERIFY(!notifyNext->isChecked());

  action = {};
  action.tag = GHOSTTY_ACTION_MOUSE_SHAPE;
  action.action.mouse_shape = GHOSTTY_MOUSE_SHAPE_TEXT;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(terminal->cursor().shape(), Qt::IBeamCursor);

  action = {};
  action.tag = GHOSTTY_ACTION_MOUSE_VISIBILITY;
  action.action.mouse_visibility = GHOSTTY_MOUSE_HIDDEN;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(terminal->cursor().shape(), Qt::BlankCursor);

  action = {};
  action.tag = GHOSTTY_ACTION_MOUSE_SHAPE;
  action.action.mouse_shape = GHOSTTY_MOUSE_SHAPE_POINTER;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(terminal->cursor().shape(), Qt::BlankCursor);

  action = {};
  action.tag = GHOSTTY_ACTION_MOUSE_VISIBILITY;
  action.action.mouse_visibility = GHOSTTY_MOUSE_VISIBLE;
  QVERIFY(terminal->handleAction(action).value_or(false));
  QCOMPARE(terminal->cursor().shape(), Qt::PointingHandCursor);

  action = {};
  action.tag = GHOSTTY_ACTION_GOTO_TAB;
  QVERIFY(!terminal->handleAction(action).has_value());
}

void WindowActionsTest::routesTabAndSplitActions() {
  GhosttyApp ghostty;
  QVERIFY(ghostty.initialize());

  MainWindow window(&ghostty);
  auto* tabBar = window.findChild<QTabBar*>(QStringLiteral("qhostty-tabs"));
  auto* stack = window.findChild<QStackedWidget*>();
  QVERIFY(tabBar != nullptr);
  QVERIFY(stack != nullptr);
  QCOMPARE(tabBar->count(), 1);

  TerminalTab* firstTab = window.currentTab();
  QVERIFY(firstTab != nullptr);
  TerminalWidget* source = firstTab->activeTerminal();
  QVERIFY(source != nullptr);

  CommandPalette palette(source->config(), source, {source});
  QVERIFY(palette.entryCount() >= 1);

  ghostty_action_s action{};
  action.tag = GHOSTTY_ACTION_FLOAT_WINDOW;
  action.action.float_window = GHOSTTY_FLOAT_WINDOW_ON;
  QVERIFY(window.handleAction(source, action).value_or(false));
  QVERIFY(window.isHidden());

  action = {};
  action.tag = GHOSTTY_ACTION_NEW_TAB;
  QVERIFY(window.handleAction(source, action).value_or(false));
  QCOMPARE(tabBar->count(), 2);

  action = {};
  action.tag = GHOSTTY_ACTION_GOTO_TAB;
  action.action.goto_tab = static_cast<ghostty_action_goto_tab_e>(1);
  QVERIFY(window.handleAction(source, action).value_or(false));
  QCOMPARE(tabBar->currentIndex(), 0);

  action.action.goto_tab = static_cast<ghostty_action_goto_tab_e>(9);
  QVERIFY(window.handleAction(source, action).value_or(false));
  QCOMPARE(tabBar->currentIndex(), 1);

  const std::optional<bool> tabNoOp = window.handleAction(source, action);
  QVERIFY(tabNoOp.has_value());
  QVERIFY(!tabNoOp.value());

  action = {};
  action.tag = GHOSTTY_ACTION_NEW_SPLIT;
  action.action.new_split = GHOSTTY_SPLIT_DIRECTION_RIGHT;
  QVERIFY(window.handleAction(source, action).value_or(false));
  QCOMPARE(firstTab->terminals().size(), 2);

  action = {};
  action.tag = GHOSTTY_ACTION_GOTO_SPLIT;
  action.action.goto_split = GHOSTTY_GOTO_SPLIT_NEXT;
  QVERIFY(window.handleAction(source, action).value_or(false));

  action = {};
  action.tag = GHOSTTY_ACTION_RESIZE_SPLIT;
  action.action.resize_split = {10, GHOSTTY_RESIZE_SPLIT_RIGHT};
  QVERIFY(window.handleAction(source, action).value_or(false));

  action = {};
  action.tag = GHOSTTY_ACTION_EQUALIZE_SPLITS;
  QVERIFY(window.handleAction(source, action).value_or(false));

  action = {};
  action.tag = GHOSTTY_ACTION_TOGGLE_SPLIT_ZOOM;
  QVERIFY(window.handleAction(source, action).value_or(false));
  QVERIFY(window.handleAction(source, action).value_or(false));

  action = {};
  action.tag = GHOSTTY_ACTION_MOVE_TAB;
  action.action.move_tab.amount = 1;
  QVERIFY(window.handleAction(source, action).value_or(false));
  QCOMPARE(stack->indexOf(firstTab), 1);
  QCOMPARE(tabBar->count(), 2);

  action = {};
  action.tag = GHOSTTY_ACTION_RENDER;
  QVERIFY(!window.handleAction(source, action).has_value());
}

int main(int argc, char** argv) {
  if (ghostty_init(static_cast<uintptr_t>(argc), argv) != 0) {
    return EXIT_FAILURE;
  }
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
  QApplication application(argc, argv);
  WindowActionsTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "tst_WindowActions.moc"
