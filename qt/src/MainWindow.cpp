#include "MainWindow.h"

#include "CommandPalette.h"
#include "GhosttyApp.h"
#include "TerminalTab.h"
#include "TerminalWidget.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDebug>
#include <QInputDialog>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#ifdef QHOSTTY_HAS_WAYLAND_TILING
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#endif

#include <algorithm>
#include <cstring>

namespace {
// Qt's public window states omit Wayland tiling. Don't let a terminal
// application break a compositor-managed layout if we can't check it.
bool allowsWindowResize(const QWindow* window) {
  if (!QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
    return true;
  }
#ifdef QHOSTTY_HAS_WAYLAND_TILING
  const auto* handle = window ? dynamic_cast<QtWaylandClient::QWaylandWindow*>(
                                    window->handle())
                              : nullptr;
  return handle && !handle->toplevelWindowTilingStates();
#else
  Q_UNUSED(window);
  return false;
#endif
}
}  // namespace

MainWindow::MainWindow(GhosttyApp* app,
                       QWidget* parent,
                       const ghostty_surface_config_s* baseConfig,
                       bool createInitialTab,
                       Role role)
    : QMainWindow(parent),
      m_app(app),
      m_tabBar(new QTabBar(this)),
      m_stack(new QStackedWidget(this)),
      m_overview(new QListWidget(this)),
      m_role(role) {
  setAttribute(Qt::WA_DeleteOnClose, true);
  setObjectName(QStringLiteral("qhostty-window"));
  setWindowTitle(QStringLiteral("Qhostty"));

  m_tabBar->setObjectName(QStringLiteral("qhostty-tabs"));
  m_tabBar->setDocumentMode(true);
  m_tabBar->setMovable(true);
  m_tabBar->setTabsClosable(true);
  m_tabBar->setExpanding(false);
  m_tabBar->setElideMode(Qt::ElideRight);
  m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
  applyConfig(m_app->config());

  auto* central = new QWidget(this);
  auto* layout = new QVBoxLayout(central);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_tabBar);
  layout->addWidget(m_stack, 1);
  layout->addWidget(m_overview, 1);
  setCentralWidget(central);
  resize(1000, 650);
  if (!isQuickTerminal()) {
    const char* fullscreen = nullptr;
    bool maximize = false;
    const auto config = m_app->config();
    ghostty_config_get(config, &fullscreen, "fullscreen", sizeof("fullscreen") - 1);
    ghostty_config_get(config, &maximize, "maximize", sizeof("maximize") - 1);
    if (fullscreen && std::strcmp(fullscreen, "false") != 0) {
      setWindowState(Qt::WindowFullScreen);
    } else if (maximize) {
      setWindowState(Qt::WindowMaximized);
    }
  }

  m_overview->hide();
  m_overview->setObjectName(QStringLiteral("qhostty-tab-overview"));
  m_overview->setAccessibleName(tr("Tab overview"));
  m_overview->setViewMode(QListView::IconMode);
  m_overview->setMovement(QListView::Static);
  m_overview->setResizeMode(QListView::Adjust);
  m_overview->setIconSize(QSize(256, 160));
  m_overview->setGridSize(QSize(288, 204));
  m_overview->setTextElideMode(Qt::ElideRight);
  auto choose = [this](QListWidgetItem* item) {
    m_tabBar->setCurrentIndex(m_overview->row(item));
    hideTabOverview();
  };
  connect(m_overview, &QListWidget::itemClicked, this, choose);
  connect(m_overview, &QListWidget::itemActivated, this, choose);
  new QShortcut(QKeySequence(Qt::Key_Escape), m_overview,
                this, &MainWindow::hideTabOverview);
  // Snapshots correspond to stack indices only until the next layout change.
  connect(m_stack, &QStackedWidget::widgetRemoved, this,
          &MainWindow::hideTabOverview);
  connect(m_tabBar, &QTabBar::currentChanged, this,
          &MainWindow::hideTabOverview);

  connect(m_tabBar, &QTabBar::currentChanged, m_stack,
          &QStackedWidget::setCurrentIndex);
  connect(m_tabBar, &QTabBar::currentChanged, this, [this](int) {
    if (TerminalTab* tab = currentTab(); tab != nullptr) {
      if (m_titleOverride.isEmpty()) {
        setWindowTitle(tab->title());
      }
      if (tab->activeTerminal() != nullptr) {
        tab->activeTerminal()->setFocus(Qt::OtherFocusReason);
      }
    }
  });
  connect(m_tabBar, &QTabBar::tabCloseRequested, this, &MainWindow::closeTab);
  connect(m_tabBar, &QTabBar::tabMoved, this, [this](int from, int to) {
    QWidget* page = m_stack->widget(from);
    if (page == nullptr) {
      return;
    }
    m_stack->removeWidget(page);
    m_stack->insertWidget(to, page);
    m_stack->setCurrentIndex(m_tabBar->currentIndex());
  });
  connect(m_tabBar, &QTabBar::customContextMenuRequested, this,
          [this](const QPoint& position) {
            auto* page = m_stack->widget(m_tabBar->tabAt(position));
            if (page == nullptr) {
              return;
            }
            auto* menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            // A shell may exit and shift the tab indices while the menu is open.
            menu->addAction(tr("Detach Tab"), page,
                            [this, page] { detachTab(m_stack->indexOf(page)); });
            menu->popup(m_tabBar->mapToGlobal(position));
          });

  m_app->registerWindow(this);
  if (isQuickTerminal()) {
    // Follow focus into our dialogs and popups, including when the user
    // switches directly from a dialog to an unrelated window.
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this,
            [this, focused = false]() mutable {
              const bool wasFocused = focused;
              focused = ownsFocus();
              if (wasFocused && !focused && m_quickTerminalAutohide &&
                  isVisible()) {
                // Wayland may briefly report no focus between two windows.
                QTimer::singleShot(50, this, [this]() {
                  if (m_quickTerminalAutohide && isVisible() &&
                      !ownsFocus()) {
                    hide();
                  }
                });
              }
            });
  }

  if (createInitialTab) {
    addTab(baseConfig);
  }
}

MainWindow::~MainWindow() {
  m_app->unregisterWindow(this);
}

void MainWindow::applyConfig(ghostty_config_t config) {
  const char* value = nullptr;
  m_appendTabs = config &&
                 ghostty_config_get(config, &value, "window-new-tab-position",
                                    sizeof("window-new-tab-position") - 1) &&
                 value && std::strcmp(value, "end") == 0;
  if (config != nullptr &&
      ghostty_config_get(config, static_cast<void*>(&value),
                         "window-show-tab-bar",
                         std::strlen("window-show-tab-bar")) &&
      value != nullptr) {
    if (std::strcmp(value, "always") == 0) {
      m_tabBarVisibility = TabBarVisibility::Always;
    } else if (std::strcmp(value, "never") == 0) {
      m_tabBarVisibility = TabBarVisibility::Never;
    } else {
      m_tabBarVisibility = TabBarVisibility::Auto;
    }
  } else {
    m_tabBarVisibility = TabBarVisibility::Auto;
  }
  if (!isQuickTerminal() && config &&
      ghostty_config_get(config, &value, "window-decoration",
                         sizeof("window-decoration") - 1)) {
    const bool frameless = value && std::strcmp(value, "none") == 0;
    if (frameless != m_frameless) {
      m_frameless = frameless;
      setFrameless(frameless);
    }
  }
  updateTabBarVisibility();
}

void MainWindow::setFrameless(bool frameless) {
  const bool wasVisible = isVisible();
  const QRect previousGeometry = geometry();
  const Qt::WindowStates previousState = windowState();
  setWindowFlag(Qt::FramelessWindowHint, frameless);
  setGeometry(previousGeometry);
  setWindowState(previousState);
  if (wasVisible) {
    show();
  }
}

int MainWindow::addTab(const ghostty_surface_config_s* baseConfig) {
  auto* tab = new TerminalTab(m_app, m_stack, baseConfig);
  return adoptTab(tab, tr("Terminal"));
}

int MainWindow::adoptTab(TerminalTab* tab, const QString& title) {
  if (tab == nullptr) {
    return -1;
  }
  tab->setParent(m_stack);
  const int index = m_stack->insertWidget(
      m_appendTabs ? m_stack->count() : m_tabBar->currentIndex() + 1, tab);
  m_tabBar->insertTab(index, title);
  m_tabBar->setCurrentIndex(index);
  updateTabBarVisibility();
  connectTab(tab);
  return index;
}

std::optional<bool> MainWindow::handleAction(TerminalWidget* source,
                                             const ghostty_action_s& action) {
  TerminalTab* tab = source != nullptr ? tabFor(source) : currentTab();
  const int targetIndex =
      tab != nullptr ? m_stack->indexOf(tab) : m_tabBar->currentIndex();
  switch (action.tag) {
    case GHOSTTY_ACTION_NEW_TAB: {
      ghostty_surface_config_s config =
          source != nullptr
              ? source->inheritedConfig(GHOSTTY_SURFACE_CONTEXT_TAB)
              : ghostty_surface_config_new();
      addTab(&config);
      if (source != nullptr) {
        source->freeInheritedConfig(config);
      }
      return true;
    }
    case GHOSTTY_ACTION_CLOSE_TAB: {
      if (targetIndex < 0) {
        return false;
      }
      const auto mode = action.action.close_tab_mode;
      if (mode == GHOSTTY_ACTION_CLOSE_TAB_MODE_OTHER ||
          mode == GHOSTTY_ACTION_CLOSE_TAB_MODE_RIGHT) {
        QList<QPointer<TerminalTab>> tabs;
        for (int i = m_stack->count() - 1; i >= 0; --i) {
          if (i > targetIndex ||
              (i < targetIndex && mode == GHOSTTY_ACTION_CLOSE_TAB_MODE_OTHER)) {
            tabs.append(qobject_cast<TerminalTab*>(m_stack->widget(i)));
          }
        }
        closeTabs(tabs);
      } else {
        closeTab(targetIndex);
      }
      return true;
    }
    case GHOSTTY_ACTION_NEW_SPLIT:
      return tab != nullptr &&
             tab->newSplit(source, action.action.new_split) != nullptr;
    case GHOSTTY_ACTION_GOTO_SPLIT:
      return tab != nullptr && tab->focusSplit(action.action.goto_split);
    case GHOSTTY_ACTION_RESIZE_SPLIT:
      return tab != nullptr && tab->resizeSplit(action.action.resize_split);
    case GHOSTTY_ACTION_EQUALIZE_SPLITS:
      if (tab != nullptr) {
        tab->equalizeSplits();
        return true;
      }
      return false;
    case GHOSTTY_ACTION_TOGGLE_SPLIT_ZOOM:
      return tab != nullptr && tab->toggleZoom();
    case GHOSTTY_ACTION_MOVE_TAB_TO_NEW_WINDOW:
      if (tab == nullptr || targetIndex < 0 || m_stack->count() < 2) {
        return false;
      }
      detachTab(targetIndex);
      return true;
    case GHOSTTY_ACTION_MOVE_TAB: {
      const int from = targetIndex;
      const int count = m_tabBar->count();
      if (from < 0 || count < 2) {
        return false;
      }
      int to = (from + static_cast<int>(action.action.move_tab.amount)) % count;
      if (to < 0) {
        to += count;
      }
      m_tabBar->moveTab(from, to);
      return true;
    }
    case GHOSTTY_ACTION_GOTO_TAB:
      return selectTab(static_cast<int>(action.action.goto_tab));
    case GHOSTTY_ACTION_TOGGLE_MAXIMIZE:
      isMaximized() ? showNormal() : showMaximized();
      return true;
    case GHOSTTY_ACTION_TOGGLE_FULLSCREEN:
      isFullScreen() ? showNormal() : showFullScreen();
      return true;
    case GHOSTTY_ACTION_TOGGLE_COMMAND_PALETTE:
      toggleCommandPalette(source);
      return true;
    case GHOSTTY_ACTION_TOGGLE_WINDOW_DECORATIONS: {
      setFrameless(!windowFlags().testFlag(Qt::FramelessWindowHint));
      return true;
    }
    case GHOSTTY_ACTION_TOGGLE_VISIBILITY:
      if (isVisible()) {
        hide();
      } else {
        show();
        raise();
        activateWindow();
      }
      return true;
    case GHOSTTY_ACTION_FLOAT_WINDOW: {
      const auto mode = action.action.float_window;
      const bool current = windowFlags().testFlag(Qt::WindowStaysOnTopHint);
      const bool enabled = mode == GHOSTTY_FLOAT_WINDOW_TOGGLE
                               ? !current
                               : mode == GHOSTTY_FLOAT_WINDOW_ON;
      const bool wasVisible = isVisible();
      const QRect previousGeometry = geometry();
      const Qt::WindowStates previousState = windowState();
      setWindowFlag(Qt::WindowStaysOnTopHint, enabled);
      setGeometry(previousGeometry);
      setWindowState(previousState);
      if (wasVisible) {
        show();
      }
      return true;
    }
    case GHOSTTY_ACTION_TOGGLE_BACKGROUND_OPACITY:
      qWarning() << "Background-only opacity toggling is unsupported";
      return false;
    case GHOSTTY_ACTION_TOGGLE_TAB_OVERVIEW:
      toggleTabOverview();
      return true;
    case GHOSTTY_ACTION_PRESENT_TERMINAL:
      if (tab == nullptr || !tab->present(source)) {
        return false;
      }
      m_tabBar->setCurrentIndex(targetIndex);
      show();
      raise();
      activateWindow();
      return true;
    case GHOSTTY_ACTION_RESET_WINDOW_SIZE: {
      const QSize size = property("qhosttyDefaultSize").toSize();
      resize(size.isValid() ? size : QSize(1000, 650));
      return true;
    }
    case GHOSTTY_ACTION_RESIZE_WINDOW: {
      if (source == nullptr || tab == nullptr || tab != currentTab() ||
          isQuickTerminal() || isMaximized() || isFullScreen() ||
          m_stack->count() != 1 || tab->terminals().size() != 1 ||
          !allowsWindowResize(windowHandle())) {
        return false;
      }
      // Ghostty already converted the grid to logical pixels. Add back
      // the tab bar and scrollbar, keeping zero dimensions unchanged.
      const auto request = action.action.resize_window;
      const QSize extra = size() - source->contentsRect().size();
      const QSize limit = screen()->availableSize() - (frameSize() - size());
      QSize target = size();
      if (request.width) {
        target.setWidth(std::min<qint64>(qint64(request.width) + extra.width(),
                                         limit.width()));
      }
      if (request.height) {
        target.setHeight(std::min<qint64>(qint64(request.height) + extra.height(),
                                          limit.height()));
      }
      resize(target);
      return true;
    }
    case GHOSTTY_ACTION_SET_WINDOW_TITLE:
      // All three title actions carry the same SetTitle payload.
      setTitleOverride(QString::fromUtf8(action.action.set_title.title));
      return true;
    case GHOSTTY_ACTION_PROMPT_TITLE: {
      if (targetIndex < 0 || tab == nullptr) {
        return false;
      }
      const auto kind = action.action.prompt_title;
      bool accepted = false;
      QString current;
      if (kind == GHOSTTY_PROMPT_TITLE_WINDOW) {
        current = windowTitle();
      } else if (kind == GHOSTTY_PROMPT_TITLE_TAB) {
        current = tab->title();
      } else if (source != nullptr) {
        current = source->title();
      }
      const QString title =
          QInputDialog::getText(this, tr("Change title"), tr("Title:"),
                                QLineEdit::Normal, current, &accepted);
      if (accepted) {
        if (kind == GHOSTTY_PROMPT_TITLE_WINDOW) {
          setTitleOverride(title);
        } else if (kind == GHOSTTY_PROMPT_TITLE_TAB) {
          tab->setTitleOverride(title);
        } else if (source != nullptr) {
          source->setTitle(title);
        }
      }
      return accepted;
    }
    case GHOSTTY_ACTION_CLOSE_WINDOW:
      close();
      return true;
    default:
      return std::nullopt;
  }
}

TerminalTab* MainWindow::currentTab() const {
  return qobject_cast<TerminalTab*>(m_stack->currentWidget());
}

bool MainWindow::canClose() {
  for (int index = 0; index < m_stack->count(); ++index) {
    auto* tab = qobject_cast<TerminalTab*>(m_stack->widget(index));
    if (tab != nullptr && tab->needsCloseConfirmation()) {
      return QMessageBox::question(
                 this, tr("Close window?"),
                 tr("One or more processes are still running in this window."),
                 QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel) ==
             QMessageBox::Close;
    }
  }
  return true;
}

void MainWindow::closeConfirmed() {
  setProperty("qhosttyCloseConfirmed", true);
  close();
}

bool MainWindow::ownsFocus() const {
  for (auto* widget = QApplication::activeWindow(); widget;
       widget = widget->parentWidget()) {
    if (widget == this) {
      return true;
    }
  }
  return false;
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (isQuickTerminal() && !property("qhosttyCloseConfirmed").toBool() &&
      !property("qhosttyDestroyQuickTerminal").toBool()) {
    event->ignore();
    hide();
    return;
  }
  if (property("qhosttyCloseConfirmed").toBool() || canClose()) {
    event->accept();
  } else {
    event->ignore();
  }
}

TerminalTab* MainWindow::tabFor(TerminalWidget* terminal) const {
  QWidget* current = terminal;
  while (current != nullptr) {
    if (auto* tab = qobject_cast<TerminalTab*>(current)) {
      return tab;
    }
    current = current->parentWidget();
  }
  return nullptr;
}

void MainWindow::closeTab(int index) {
  if (auto* tab = qobject_cast<TerminalTab*>(m_stack->widget(index))) {
    closeTabs({tab});
  }
}

void MainWindow::closeTabs(const QList<QPointer<TerminalTab>>& tabs) {
  const bool needsConfirmation = std::any_of(
      tabs.begin(), tabs.end(), [](const auto& tab) {
        return tab && tab->needsCloseConfirmation();
      });
  if (needsConfirmation) {
    const auto title = tabs.size() == 1 ? tr("Close tab?") : tr("Close tabs?");
    const auto message =
        tabs.size() == 1
            ? tr("One or more processes are still running in this tab.")
            : tr("Processes are still running. Close these %1 tabs?").arg(tabs.size());
    if (QMessageBox::question(this, title, message,
                              QMessageBox::Close | QMessageBox::Cancel,
                              QMessageBox::Cancel) != QMessageBox::Close) {
      return;
    }
  }

  // A shell may exit or move while the confirmation runs its event loop.
  for (const auto& tab : tabs) {
    if (tab) {
      removeTab(tab);
    }
  }
}

void MainWindow::removeTab(TerminalTab* tab) {
  const int index = m_stack->indexOf(tab);
  if (index < 0) {
    return;
  }
  m_stack->removeWidget(tab);
  m_tabBar->removeTab(index);
  updateTabBarVisibility();
  tab->deleteLater();
  if (m_tabBar->count() == 0) {
    if (isQuickTerminal()) {
      setProperty("qhosttyDestroyQuickTerminal", true);
    }
    close();
  }
}

void MainWindow::detachTab(int index) {
  if (index < 0 || index >= m_stack->count()) {
    return;
  }

  auto* tab = qobject_cast<TerminalTab*>(m_stack->widget(index));
  if (tab == nullptr) {
    return;
  }
  const QString title = m_tabBar->tabText(index);
  m_stack->removeWidget(tab);
  m_tabBar->removeTab(index);
  updateTabBarVisibility();
  tab->setParent(nullptr);

  auto* detached = new MainWindow(m_app, nullptr, nullptr, false);
  detached->adoptTab(tab, title);
  detached->resize(size());
  detached->show();
  if (m_tabBar->count() == 0) {
    if (isQuickTerminal()) {
      setProperty("qhosttyDestroyQuickTerminal", true);
    }
    close();
  }
}

void MainWindow::connectTab(TerminalTab* tab) {
  disconnect(tab, nullptr, this, nullptr);
  connect(tab, &TerminalTab::titleChanged, this,
          [this, tab](const QString& title) { updateTabTitle(tab, title); });
  connect(tab, &TerminalTab::closeRequested, this,
          [this](TerminalTab* page) { closeTab(m_stack->indexOf(page)); });
  connect(tab, &TerminalTab::configChanged, this, &MainWindow::applyConfig);
}

void MainWindow::setTitleOverride(const QString& title) {
  m_titleOverride = title;
  setWindowTitle(title.isEmpty() && currentTab() ? currentTab()->title() : title);
}

void MainWindow::updateTabTitle(TerminalTab* tab, const QString& title) {
  const int index = m_stack->indexOf(tab);
  if (index < 0 || title.isEmpty()) {
    return;
  }
  m_tabBar->setTabText(index, title);
  m_tabBar->setTabToolTip(index, title);
  if (index == m_tabBar->currentIndex() && m_titleOverride.isEmpty()) {
    setWindowTitle(title);
  }
}

void MainWindow::updateTabBarVisibility() {
  const bool visible =
      m_tabBarVisibility == TabBarVisibility::Always ||
      (m_tabBarVisibility == TabBarVisibility::Auto && m_tabBar->count() > 1);
  m_tabBar->setVisible(visible);
}

void MainWindow::toggleTabOverview() {
  if (!m_overview->isHidden()) {
    hideTabOverview();
    return;
  }
  const QSize size = m_overview->iconSize() * devicePixelRatioF();
  for (int i = 0; i < m_stack->count(); ++i) {
    const auto preview = m_stack->widget(i)->grab().scaled(
        size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    auto* item = new QListWidgetItem(QIcon(preview), m_tabBar->tabText(i),
                                     m_overview);
    item->setToolTip(item->text());
  }
  m_stack->hide();
  m_overview->show();
  m_overview->setCurrentRow(m_tabBar->currentIndex());
  m_overview->setFocus();
}

void MainWindow::hideTabOverview() {
  if (m_overview->isHidden()) {
    return;
  }
  m_overview->hide();
  m_overview->clear();
  m_stack->show();
  if (auto* tab = currentTab()) {
    tab->activeTerminal()->setFocus();
  }
}

void MainWindow::toggleCommandPalette(TerminalWidget* source) {
  if (m_commandPalette != nullptr) {
    m_commandPalette->close();
    return;
  }
  if (source == nullptr && currentTab() != nullptr) {
    source = currentTab()->activeTerminal();
  }
  if (source == nullptr) {
    return;
  }

  m_commandPalette = new CommandPalette(
      source->config(), source,
      findChildren<TerminalWidget*>(Qt::FindChildrenRecursively), this);
#ifdef QHOSTTY_HAS_LAYER_SHELL
  if (isQuickTerminal() &&
      QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
    // A regular toplevel can be stacked below the layer-shell terminal.
    m_commandPalette->setWindowFlags(Qt::Popup);
  }
#endif
  const QPoint center = mapToGlobal(rect().center());
  m_commandPalette->move(center - m_commandPalette->rect().center());
  m_commandPalette->show();
  m_commandPalette->raise();
  m_commandPalette->activateWindow();
}

bool MainWindow::selectTab(int value) {
  const int count = m_tabBar->count();
  if (count == 0) {
    return false;
  }

  int index = 0;
  if (value == GHOSTTY_GOTO_TAB_PREVIOUS) {
    index = (m_tabBar->currentIndex() - 1 + count) % count;
  } else if (value == GHOSTTY_GOTO_TAB_NEXT) {
    index = (m_tabBar->currentIndex() + 1) % count;
  } else if (value == GHOSTTY_GOTO_TAB_LAST) {
    index = count - 1;
  } else {
    if (value <= 0) {
      return false;
    }
    index = std::min(value - 1, count - 1);
  }

  if (index == m_tabBar->currentIndex()) {
    return false;
  }
  m_tabBar->setCurrentIndex(index);
  return true;
}
