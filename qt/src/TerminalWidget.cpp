#include "TerminalWidget.h"

#include "GhosttyApp.h"
#include "InputCoordinates.h"
#include "InspectorWindow.h"
#include "KeyEventTranslation.h"
#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFocusEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPalette>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollBar>
#include <QSet>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>
#ifdef QT_MULTIMEDIA_LIB
#include <QAudioOutput>
#include <QMediaPlayer>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

TerminalWidget::TerminalWidget(GhosttyApp* app,
                               QWidget* parent,
                               const ghostty_surface_config_s* baseConfig)
    : QOpenGLWidget(parent), m_app(app) {
  setObjectName(QStringLiteral("qhostty-terminal"));
  setAcceptDrops(true);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setAttribute(Qt::WA_InputMethodEnabled, true);

  m_config = baseConfig != nullptr ? *baseConfig : ghostty_surface_config_new();
  m_appliedConfig = ghostty_config_clone(m_app->config());
  ghostty_config_get(m_appliedConfig, &m_focusFollowsMouse,
                     "focus-follows-mouse", std::strlen("focus-follows-mouse"));
  if (m_config.working_directory != nullptr) {
    m_workingDirectory = QString::fromUtf8(m_config.working_directory);
    m_workingDirectoryUtf8 = m_workingDirectory.toUtf8();
    m_config.working_directory = nullptr;
  }
  if (m_config.command != nullptr) {
    m_commandUtf8 = QByteArray(m_config.command);
    m_config.command = nullptr;
  }
  if (m_config.initial_input != nullptr) {
    m_initialInputUtf8 = QByteArray(m_config.initial_input);
    m_config.initial_input = nullptr;
  }

  m_splitShade = new QWidget(this);
  m_splitShade->setObjectName(QStringLiteral("qhostty-split-shade"));
  m_splitShade->setAttribute(Qt::WA_TransparentForMouseEvents);
  m_splitShade->setAutoFillBackground(true);
  m_splitShade->hide();

  m_searchFrame = new QFrame(this);
  m_searchFrame->setObjectName(QStringLiteral("qhostty-search"));
  m_searchFrame->setFrameShape(QFrame::StyledPanel);
  m_searchFrame->setAutoFillBackground(true);
  auto* searchLayout = new QHBoxLayout(m_searchFrame);
  searchLayout->setContentsMargins(6, 4, 6, 4);
  searchLayout->setSpacing(4);
  m_searchEdit = new QLineEdit(m_searchFrame);
  m_searchEdit->setPlaceholderText(tr("Search"));
  m_searchEdit->installEventFilter(this);
  m_searchCount = new QLabel(m_searchFrame);
  auto searchButton = [this](const QString& name) {
    auto* button = new QToolButton(m_searchFrame);
    button->setToolTip(name);
    button->setAccessibleName(name);
    return button;
  };
  auto* previous = searchButton(tr("Previous"));
  previous->setArrowType(Qt::UpArrow);
  auto* next = searchButton(tr("Next"));
  next->setArrowType(Qt::DownArrow);
  auto* close = searchButton(tr("Close"));
  close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
  searchLayout->addWidget(m_searchEdit);
  searchLayout->addWidget(m_searchCount);
  searchLayout->addWidget(previous);
  searchLayout->addWidget(next);
  searchLayout->addWidget(close);
  m_searchFrame->hide();

  connect(m_searchEdit, &QLineEdit::textChanged, this,
          [this](const QString& needle) {
            runBindingAction(QStringLiteral("search:") + needle);
          });
  connect(previous, &QToolButton::clicked, this, [this]() {
    runBindingAction(QStringLiteral("navigate_search:previous"));
  });
  connect(next, &QToolButton::clicked, this, [this]() {
    runBindingAction(QStringLiteral("navigate_search:next"));
  });
  connect(close, &QToolButton::clicked, this,
          [this]() { runBindingAction(QStringLiteral("end_search")); });

  m_statusOverlay = new QLabel(this);
  m_statusOverlay->setObjectName(QStringLiteral("qhostty-status"));
  m_statusOverlay->setFrameShape(QFrame::StyledPanel);
  m_statusOverlay->setAlignment(Qt::AlignCenter);
  m_statusOverlay->setWordWrap(true);
  m_statusOverlay->hide();

  m_resizeOverlay = new QLabel(this);
  m_resizeOverlay->setObjectName(QStringLiteral("qhostty-resize"));
  m_resizeOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
  m_resizeOverlay->setStyleSheet(QStringLiteral(
      "background-color: #202124; color: white; border: 1px solid #808080;"
      "padding: 4px 8px; border-radius: 5px;"));
  m_resizeOverlay->hide();
  m_resizeTimer = new QTimer(this);
  m_resizeTimer->setSingleShot(true);
  connect(m_resizeTimer, &QTimer::timeout, m_resizeOverlay, &QLabel::hide);

  m_readonlyBadge = new QLabel(tr("Read-only"), this);
  m_readonlyBadge->setObjectName(QStringLiteral("qhostty-readonly"));
  m_readonlyBadge->setFrameShape(QFrame::StyledPanel);
  m_readonlyBadge->setContentsMargins(6, 3, 6, 3);
  m_readonlyBadge->hide();

  m_keyStateBadge = new QLabel(this);
  m_keyStateBadge->setObjectName(QStringLiteral("qhostty-key-state"));
  m_keyStateBadge->setFrameShape(QFrame::StyledPanel);
  m_keyStateBadge->setContentsMargins(6, 3, 6, 3);
  m_keyStateBadge->hide();

  m_progressBar = new QProgressBar(this);
  m_progressBar->setObjectName(QStringLiteral("qhostty-progress"));
  m_progressBar->setTextVisible(false);
  m_progressBar->setFixedHeight(4);
  m_progressBar->hide();
  m_progressTimer = new QTimer(this);
  m_progressTimer->setSingleShot(true);
  m_progressTimer->setInterval(15000);
  connect(m_progressTimer, &QTimer::timeout, m_progressBar, &QWidget::hide);

  m_scrollBar = new QScrollBar(Qt::Vertical, this);
  m_scrollBar->setAutoFillBackground(true);
  updateScrollbarPalette();
  m_scrollBar->setObjectName(QStringLiteral("qhostty-scrollbar"));
  m_scrollBar->hide();
  connect(m_scrollBar, &QScrollBar::valueChanged, this, [this](int value) {
    if (m_scrollMaximum == 0 || m_scrollBar->maximum() == 0) {
      return;
    }
    const uint64_t row = static_cast<uint64_t>(
        std::llround(static_cast<double>(value) / m_scrollBar->maximum() *
                     static_cast<double>(m_scrollMaximum)));
    runBindingAction(QStringLiteral("scroll_to_row:%1").arg(row));
  });

  setupContextMenu();
  m_app->registerSurface(this);
}

void TerminalWidget::setupContextMenu() {
  m_contextMenu = new QMenu(this);
  m_contextMenu->setObjectName(QStringLiteral("qhostty-context-menu"));

  const auto addBindingAction = [this](QMenu* menu, const QString& label,
                                       const QString& binding) {
    QAction* item = menu->addAction(label);
    item->setData(binding);
    connect(item, &QAction::triggered, this,
            [this, item]() { runBindingAction(item->data().toString()); });
    return item;
  };

  addBindingAction(m_contextMenu, tr("Copy"),
                   QStringLiteral("copy_to_clipboard"));
  addBindingAction(m_contextMenu, tr("Paste"),
                   QStringLiteral("paste_from_clipboard"));
  m_notifyNextCommandAction =
      m_contextMenu->addAction(tr("Notify on Next Command Finish"));
  m_notifyNextCommandAction->setObjectName(
      QStringLiteral("qhostty-notify-next-command"));
  m_notifyNextCommandAction->setCheckable(true);

  m_contextMenu->addSeparator();
  addBindingAction(m_contextMenu, tr("Clear"), QStringLiteral("clear_screen"));
  addBindingAction(m_contextMenu, tr("Reset"), QStringLiteral("reset"));

  m_contextMenu->addSeparator();
  QMenu* splitMenu = m_contextMenu->addMenu(tr("Split"));
  splitMenu->setObjectName(QStringLiteral("qhostty-context-split-menu"));
  addBindingAction(splitMenu, tr("Change Title…"),
                   QStringLiteral("prompt_surface_title"));
  addBindingAction(splitMenu, tr("Split Up"), QStringLiteral("new_split:up"));
  addBindingAction(splitMenu, tr("Split Down"),
                   QStringLiteral("new_split:down"));
  addBindingAction(splitMenu, tr("Split Left"),
                   QStringLiteral("new_split:left"));
  addBindingAction(splitMenu, tr("Split Right"),
                   QStringLiteral("new_split:right"));
  addBindingAction(splitMenu, tr("Close Split"),
                   QStringLiteral("close_surface"));

  QMenu* tabMenu = m_contextMenu->addMenu(tr("Tab"));
  tabMenu->setObjectName(QStringLiteral("qhostty-context-tab-menu"));
  addBindingAction(tabMenu, tr("Change Tab Title…"),
                   QStringLiteral("prompt_tab_title"));
  addBindingAction(tabMenu, tr("New Tab"), QStringLiteral("new_tab"));
  addBindingAction(tabMenu, tr("Close Tab"), QStringLiteral("close_tab"));

  QMenu* windowMenu = m_contextMenu->addMenu(tr("Window"));
  windowMenu->setObjectName(QStringLiteral("qhostty-context-window-menu"));
  addBindingAction(windowMenu, tr("New Window"), QStringLiteral("new_window"));
  addBindingAction(windowMenu, tr("Close Window"),
                   QStringLiteral("close_window"));

  m_contextMenu->addSeparator();
  QMenu* configMenu = m_contextMenu->addMenu(tr("Config"));
  configMenu->setObjectName(QStringLiteral("qhostty-context-config-menu"));
  addBindingAction(configMenu, tr("Open Configuration"),
                   QStringLiteral("open_config"));
  addBindingAction(configMenu, tr("Reload Configuration"),
                   QStringLiteral("reload_config"));

  connect(m_contextMenu, &QMenu::aboutToHide, this,
          [this]() { setFocus(Qt::PopupFocusReason); });
}

TerminalWidget::~TerminalWidget() {
  if (context() != nullptr) {
    disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this,
               &TerminalWidget::cleanupContext);
    cleanupContext();
  }
  emit surfaceClosing();
  destroySurface();
  if (m_appliedConfig != nullptr) {
    ghostty_config_free(m_appliedConfig);
    m_appliedConfig = nullptr;
  }
  m_app->unregisterSurface(this);
}

void TerminalWidget::setTitle(const QString& title) {
  m_title = title;
  emit titleChanged(m_title);
}

ghostty_surface_config_s TerminalWidget::inheritedConfig(
    ghostty_surface_context_e context) const {
  if (m_surface != nullptr) {
    return ghostty_surface_inherited_config(m_surface, context);
  }

  ghostty_surface_config_s config = ghostty_surface_config_new();
  config.context = context;
  return config;
}

void TerminalWidget::freeInheritedConfig(
    ghostty_surface_config_s& config) const {
  if (m_surface != nullptr) {
    ghostty_surface_free_inherited_config(m_surface, &config);
  }
}

ghostty_clipboard_read_result_e TerminalWidget::readClipboard(
    ghostty_clipboard_e location, void* state, const char* const* mimes,
    size_t count, bool list) {
  QClipboard* clipboard = QGuiApplication::clipboard();
  const bool selection = location != GHOSTTY_CLIPBOARD_STANDARD;
  if (m_surface == nullptr || (selection && !clipboard->supportsSelection())) {
    return GHOSTTY_CLIPBOARD_READ_UNSUPPORTED;
  }
  const QMimeData* mime = clipboard->mimeData(
      selection ? QClipboard::Selection : QClipboard::Clipboard);
  if (mime == nullptr) {
    return GHOSTTY_CLIPBOARD_READ_UNAVAILABLE;
  }

  std::vector<QByteArray> data;
  std::vector<ghostty_clipboard_content_s> contents;
  QSet<QString> seen;
  data.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const QString type = QString::fromUtf8(mimes[i]);
    if (seen.contains(type) || !mime->hasFormat(type)) {
      continue;
    }
    seen.insert(type);
    data.push_back(type == QStringLiteral("text/plain") ? mime->text().toUtf8()
                                                       : mime->data(type));
    contents.push_back({mimes[i], data.back().constData(),
                        static_cast<size_t>(data.back().size())});
  }
  if (contents.empty() && !list) {
    return GHOSTTY_CLIPBOARD_READ_UNAVAILABLE;
  }

  std::vector<QByteArray> formats;
  std::vector<const char*> available;
  if (list) {
    for (const QString& type : mime->formats()) {
      formats.push_back(type.toUtf8());
    }
    for (const auto& type : formats) {
      available.push_back(type.constData());
    }
  }
  const ghostty_clipboard_complete_s result{
      contents.data(), contents.size(), available.data(), available.size(),
      false, false};
  ghostty_surface_complete_clipboard_request(m_surface, &result, state);
  return GHOSTTY_CLIPBOARD_READ_STARTED;
}

bool TerminalWidget::confirmClipboard(
    const QString& operation, const ghostty_clipboard_content_s* contents,
    size_t count) {
  QDialog prompt(this);
  prompt.setWindowTitle(tr("Clipboard confirmation"));
  auto* layout = new QVBoxLayout(&prompt);
  layout->addWidget(new QLabel(operation, &prompt));
  for (size_t i = 0; i < count; ++i) {
    const auto& item = contents[i];
    if (!item.mime || !item.data || std::strcmp(item.mime, "text/plain") != 0) {
      continue;
    }

    // Bound the text document independently of the size of the transfer.
    constexpr size_t limit = 64 * 1024;
    auto* preview = new QPlainTextEdit(&prompt);
    preview->setReadOnly(true);
    preview->setPlainText(
        QString::fromUtf8(item.data, std::min(item.len, limit)));
    layout->addWidget(preview);
    if (item.len > limit) {
      layout->addWidget(new QLabel(
          tr("Only the first 64 KiB are shown. Yes allows the entire transfer."),
          &prompt));
    }
    break;
  }

  auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Yes | QDialogButtonBox::No, &prompt);
  // Match QMessageBox's unmodified Yes/No mnemonics.
  for (auto* button : buttons->buttons()) {
    const auto mnemonic = button->shortcut();
    if (!mnemonic.isEmpty()) {
      button->setShortcut(QKeySequence(mnemonic[0].key()));
    }
  }
  buttons->button(QDialogButtonBox::No)->setDefault(true);
  buttons->button(QDialogButtonBox::No)->setFocus();
  connect(buttons, &QDialogButtonBox::accepted, &prompt, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &prompt, &QDialog::reject);
  layout->addWidget(buttons);
  prompt.resize(500, prompt.sizeHint().height());

#ifdef QHOSTTY_HAS_LAYER_SHELL
  auto* main = qobject_cast<MainWindow*>(window());
  if (main && main->isQuickTerminal() &&
      QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
    prompt.setWindowFlags(Qt::Popup);
    prompt.move(mapToGlobal(rect().center()) - prompt.rect().center());
  }
#endif
  return prompt.exec() == QDialog::Accepted;
}

void TerminalWidget::confirmReadClipboard(
    const ghostty_clipboard_confirm_s* contents, void* state,
    ghostty_clipboard_request_e request) {
  if (m_surface == nullptr) {
    return;
  }
  QString operation = tr("Allow the terminal to read the clipboard?");
  if (request == GHOSTTY_CLIPBOARD_REQUEST_PASTE) {
    operation = tr("Paste clipboard contents into the terminal?");
  } else if (request == GHOSTTY_CLIPBOARD_REQUEST_KITTY_WRITE ||
             request == GHOSTTY_CLIPBOARD_REQUEST_OSC_52_WRITE) {
    operation = tr("Allow the terminal to write to the clipboard?");
  }
  if (!confirmClipboard(operation, contents->contents, contents->contents_len)) {
    ghostty_surface_deny_clipboard_request(m_surface, state);
    return;
  }
  const ghostty_clipboard_complete_s result{
      contents->contents, contents->contents_len, contents->available,
      contents->available_len, true, false};
  ghostty_surface_complete_clipboard_request(m_surface, &result, state);
}

void TerminalWidget::writeClipboard(ghostty_clipboard_e location,
                                    const ghostty_clipboard_content_s* contents,
                                    size_t count,
                                    bool confirm) {
  if (contents == nullptr || count == 0) {
    return;
  }

  if (confirm && !confirmClipboard(
                     tr("Allow the terminal to write to the clipboard?"),
                     contents, count)) {
    return;
  }

  QClipboard* clipboard = QGuiApplication::clipboard();
  if (location != GHOSTTY_CLIPBOARD_STANDARD &&
      !clipboard->supportsSelection()) {
    return;
  }

  auto* mime = new QMimeData();
  for (size_t index = 0; index < count; ++index) {
    if (contents[index].mime == nullptr || contents[index].data == nullptr) {
      continue;
    }

    const QByteArray type(contents[index].mime);
    const QByteArray data(contents[index].data, contents[index].len);
    if (type == "text/plain") {
      mime->setText(QString::fromUtf8(data));
    } else if (type == "text/html") {
      mime->setHtml(QString::fromUtf8(data));
    } else {
      mime->setData(type, data);
    }
  }

  const QClipboard::Mode mode = location != GHOSTTY_CLIPBOARD_STANDARD
                                    ? QClipboard::Selection
                                    : QClipboard::Clipboard;
  clipboard->setMimeData(mime, mode);
}

void TerminalWidget::requestClose(bool processAlive) {
  if (processAlive && m_surface != nullptr &&
      ghostty_surface_needs_confirm_quit(m_surface)) {
    const auto answer = QMessageBox::question(
        this, tr("Close terminal?"),
        tr("A process is still running in this terminal."),
        QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Close) {
      return;
    }
  }

  emit closeRequested(this);
}

std::optional<bool> TerminalWidget::handleAction(
    const ghostty_action_s& action) {
  switch (action.tag) {
    case GHOSTTY_ACTION_RENDER:
      update();
      return true;
    case GHOSTTY_ACTION_SET_TITLE:
      setTitle(QString::fromUtf8(action.action.set_title.title));
      return true;
    case GHOSTTY_ACTION_SET_TAB_TITLE:
      emit tabTitleChanged(
          QString::fromUtf8(action.action.set_tab_title.title));
      return true;
    case GHOSTTY_ACTION_PWD:
      m_workingDirectory = QString::fromUtf8(action.action.pwd.pwd);
      m_workingDirectoryUtf8 = m_workingDirectory.toUtf8();
      return true;
    case GHOSTTY_ACTION_CELL_SIZE:
      m_cellSize = QSize(static_cast<int>(action.action.cell_size.width),
                         static_cast<int>(action.action.cell_size.height));
      return true;
    case GHOSTTY_ACTION_SIZE_LIMIT: {
      const qreal scale = std::max<qreal>(1.0, devicePixelRatioF());
      setMinimumSize(qCeil(action.action.size_limit.min_width / scale),
                     qCeil(action.action.size_limit.min_height / scale));
      if (action.action.size_limit.max_width > 0 &&
          action.action.size_limit.max_height > 0) {
        setMaximumSize(qFloor(action.action.size_limit.max_width / scale),
                       qFloor(action.action.size_limit.max_height / scale));
      }
      return true;
    }
    case GHOSTTY_ACTION_INITIAL_SIZE: {
      if (window() != nullptr &&
          m_config.context == GHOSTTY_SURFACE_CONTEXT_WINDOW &&
          !window()->property("qhosttyInitialSizeApplied").toBool()) {
        const QSize size(static_cast<int>(action.action.initial_size.width),
                         static_cast<int>(action.action.initial_size.height));
        window()->setProperty("qhosttyInitialSizeApplied", true);
        window()->setProperty("qhosttyDefaultSize", size);
        window()->resize(size);
      }
      return true;
    }
    case GHOSTTY_ACTION_MOUSE_SHAPE:
      setMouseShape(action.action.mouse_shape);
      return true;
    case GHOSTTY_ACTION_MOUSE_VISIBILITY:
      setMouseVisible(action.action.mouse_visibility == GHOSTTY_MOUSE_VISIBLE);
      return true;
    case GHOSTTY_ACTION_RING_BELL:
      ringBell();
      return true;
    case GHOSTTY_ACTION_OPEN_URL: {
      const auto& url = action.action.open_url;
      return QDesktopServices::openUrl(
          QUrl(QString::fromUtf8(url.url, static_cast<qsizetype>(url.len))));
    }
    case GHOSTTY_ACTION_EXPORT_TERMINAL_IO: {
      const auto& data = action.action.export_terminal_io;
      if (data.contents == nullptr) {
        return false;
      }
      const QString path = QFileDialog::getSaveFileName(
          this, tr("Export terminal data"), QStringLiteral("terminal.txt"));
      if (path.isEmpty()) {
        return true;
      }
      QSaveFile file(path);
      if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export failed"), file.errorString());
        return true;
      }
      file.write(data.contents, static_cast<qint64>(data.len));
      if (!file.commit()) {
        QMessageBox::warning(this, tr("Export failed"), file.errorString());
      }
      return true;
    }
    case GHOSTTY_ACTION_COPY_TITLE_TO_CLIPBOARD:
      QGuiApplication::clipboard()->setText(m_title);
      return true;
    case GHOSTTY_ACTION_MOUSE_OVER_LINK: {
      const auto& link = action.action.mouse_over_link;
      setToolTip(
          link.url == nullptr
              ? QString()
              : QString::fromUtf8(link.url, static_cast<qsizetype>(link.len)));
      return true;
    }
    case GHOSTTY_ACTION_RENDERER_HEALTH:
      if (action.action.renderer_health == GHOSTTY_RENDERER_HEALTH_HEALTHY) {
        m_statusOverlay->hide();
      } else {
        m_statusOverlay->setText(
            tr("The terminal renderer stopped unexpectedly."));
        m_statusOverlay->show();
        layoutOverlays();
      }
      return true;
    case GHOSTTY_ACTION_SHOW_CHILD_EXITED:
      m_statusOverlay->setText(tr("The shell exited with status %1.")
                                   .arg(action.action.child_exited.exit_code));
      m_statusOverlay->show();
      layoutOverlays();
      return true;
    case GHOSTTY_ACTION_INSPECTOR: {
      const auto mode = action.action.inspector;
      const bool shouldShow =
          mode == GHOSTTY_INSPECTOR_SHOW ||
          (mode == GHOSTTY_INSPECTOR_TOGGLE &&
           (m_inspectorWindow == nullptr || !m_inspectorWindow->isVisible()));
      if (!shouldShow) {
        if (m_inspectorWindow != nullptr) {
          m_inspectorWindow->hide();
        }
        return true;
      }
      if (m_inspectorWindow == nullptr) {
        m_inspectorWindow = new InspectorWindow(this, window());
      }
      m_inspectorWindow->show();
      m_inspectorWindow->raise();
      m_inspectorWindow->activateWindow();
      return true;
    }
    case GHOSTTY_ACTION_RENDER_INSPECTOR:
      if (m_inspectorWindow == nullptr) {
        return false;
      }
      m_inspectorWindow->requestRender();
      return true;
    case GHOSTTY_ACTION_START_SEARCH:
      showSearch(action.action.start_search.needle);
      return true;
    case GHOSTTY_ACTION_END_SEARCH:
      m_searchFrame->hide();
      setFocus(Qt::OtherFocusReason);
      return true;
    case GHOSTTY_ACTION_SEARCH_TOTAL:
      m_searchTotal = action.action.search_total.total;
      updateSearchCount();
      return true;
    case GHOSTTY_ACTION_SEARCH_SELECTED:
      m_searchSelected = action.action.search_selected.selected;
      updateSearchCount();
      return true;
    case GHOSTTY_ACTION_SHOW_ON_SCREEN_KEYBOARD:
      QGuiApplication::inputMethod()->show();
      return true;
    case GHOSTTY_ACTION_CONFIG_CHANGE: {
      if (action.action.config_change.config == nullptr) {
        return false;
      }
      ghostty_config_t applied =
          ghostty_config_clone(action.action.config_change.config);
      if (applied == nullptr) {
        return false;
      }
      if (m_appliedConfig != nullptr) {
        ghostty_config_free(m_appliedConfig);
      }
      m_appliedConfig = applied;
      m_resizeOverlay->hide();
      updateScrollbarPalette();
      setBellIndicators(false, false);

      m_focusFollowsMouse = false;
      ghostty_config_get(m_appliedConfig, &m_focusFollowsMouse,
                         "focus-follows-mouse",
                         std::strlen("focus-follows-mouse"));
      bool progressEnabled = true;
      ghostty_config_get(m_appliedConfig, &progressEnabled, "progress-style",
                         std::strlen("progress-style"));
      if (!progressEnabled) {
        m_progressTimer->stop();
        m_progressBar->hide();
      }
      const char* scrollbarMode = nullptr;
      if (ghostty_config_get(m_appliedConfig,
                             static_cast<void*>(&scrollbarMode), "scrollbar",
                             std::strlen("scrollbar")) &&
          scrollbarMode != nullptr && QByteArray(scrollbarMode) == "never") {
        m_scrollMaximum = 0;
        m_scrollBar->hide();
      }
      layoutOverlays();
      emit configChanged(m_appliedConfig);
      return true;
    }
    case GHOSTTY_ACTION_SCROLLBAR:
      updateScrollbar(action.action.scrollbar);
      return true;
    case GHOSTTY_ACTION_PROGRESS_REPORT:
      updateProgress(action.action.progress_report);
      return true;
    case GHOSTTY_ACTION_READONLY:
      m_readonlyBadge->setVisible(action.action.readonly ==
                                  GHOSTTY_READONLY_ON);
      layoutOverlays();
      return true;
    case GHOSTTY_ACTION_KEY_SEQUENCE:
      if (action.action.key_sequence.active) {
        const ghostty_input_trigger_s trigger =
            action.action.key_sequence.trigger;
        QStringList parts;
        if (trigger.mods & GHOSTTY_MODS_CTRL) {
          parts.append(tr("Ctrl"));
        }
        if (trigger.mods & GHOSTTY_MODS_ALT) {
          parts.append(tr("Alt"));
        }
        if (trigger.mods & GHOSTTY_MODS_SHIFT) {
          parts.append(tr("Shift"));
        }
        if (trigger.mods & GHOSTTY_MODS_SUPER) {
          parts.append(tr("Meta"));
        }
        if (trigger.tag == GHOSTTY_TRIGGER_UNICODE) {
          const char32_t codepoint = static_cast<char32_t>(trigger.key.unicode);
          parts.append(QString::fromUcs4(&codepoint, 1));
        } else if (trigger.tag == GHOSTTY_TRIGGER_PHYSICAL) {
          const auto key = trigger.key.physical;
          if (key >= GHOSTTY_KEY_A && key <= GHOSTTY_KEY_Z) {
            parts.append(
                QChar(QLatin1Char('A').unicode() + key - GHOSTTY_KEY_A));
          } else if (key >= GHOSTTY_KEY_DIGIT_0 && key <= GHOSTTY_KEY_DIGIT_9) {
            parts.append(
                QChar(QLatin1Char('0').unicode() + key - GHOSTTY_KEY_DIGIT_0));
          } else {
            parts.append(tr("Key %1").arg(static_cast<int>(key)));
          }
        }
        m_keySequence.append(parts.join(QLatin1Char('+')));
      } else {
        m_keySequence.clear();
      }
      updateKeyState();
      return true;
    case GHOSTTY_ACTION_KEY_TABLE:
      if (action.action.key_table.tag == GHOSTTY_KEY_TABLE_ACTIVATE) {
        const auto& value = action.action.key_table.value.activate;
        m_keyTables.append(
            QString::fromUtf8(value.name, static_cast<qsizetype>(value.len)));
      } else if (action.action.key_table.tag == GHOSTTY_KEY_TABLE_DEACTIVATE) {
        if (!m_keyTables.isEmpty()) {
          m_keyTables.removeLast();
        }
      } else if (action.action.key_table.tag ==
                 GHOSTTY_KEY_TABLE_DEACTIVATE_ALL) {
        m_keyTables.clear();
      }
      updateKeyState();
      return true;
    case GHOSTTY_ACTION_COMMAND_FINISHED:
      commandFinished(action.action.command_finished);
      return true;
    case GHOSTTY_ACTION_SELECTION_CHANGED:
    case GHOSTTY_ACTION_COLOR_CHANGE:
      return true;
    default:
      return std::nullopt;
  }
}

void TerminalWidget::initializeGL() {
  connect(context(), &QOpenGLContext::aboutToBeDestroyed, this,
          &TerminalWidget::cleanupContext, Qt::DirectConnection);

  m_blitter = std::make_unique<QOpenGLTextureBlitter>();
  m_blitter->create();

  if (m_surface == nullptr) {
    createSurface();
  }

  syncSurfaceMetrics();
}

void TerminalWidget::paintGL() {
  QOpenGLFunctions* gl = context()->functions();
  gl->glClearColor(0, 0, 0, 1);
  gl->glClear(GL_COLOR_BUFFER_BIT);
  if (m_surface == nullptr) {
    return;
  }

  presentFrame();
  if (m_frameTexture == 0 || !m_blitter->isCreated()) {
    return;
  }

  // The renderer draws bottom-up at device-pixel size. Keep one texel per
  // device pixel, anchored top-left, so a frame that lags a resize is cropped
  // or padded instead of stretched.
  const qreal scale = devicePixelRatioF();
  const QRect viewport(0, 0, qRound(width() * scale), qRound(height() * scale));
  const QRect target(QPoint(0, 0), m_frameSize);
  gl->glDisable(GL_BLEND);
  m_blitter->bind();
  m_blitter->setRedBlueSwizzle(false);
  m_blitter->blit(m_frameTexture,
                  QOpenGLTextureBlitter::targetTransform(target, viewport),
                  QOpenGLTextureBlitter::OriginBottomLeft);
  m_blitter->release();
}

void TerminalWidget::resizeGL(int, int) {
  syncSurfaceMetrics();
}

void TerminalWidget::resizeEvent(QResizeEvent* event) {
  QOpenGLWidget::resizeEvent(event);
  layoutOverlays();
  if (m_surface) {
    showResizeOverlay(!event->oldSize().isValid());
  }
}

void TerminalWidget::showResizeOverlay(bool initial) {
  const char* mode = "after-first";
  ghostty_config_get(m_appliedConfig, &mode, "resize-overlay",
                     std::strlen("resize-overlay"));
  if (std::strcmp(mode, "never") == 0 ||
      (initial && std::strcmp(mode, "always") != 0)) {
    return;
  }

  const char* position = "center";
  uint64_t duration = 750000000;
  ghostty_config_get(m_appliedConfig, &position, "resize-overlay-position",
                     std::strlen("resize-overlay-position"));
  ghostty_config_get(m_appliedConfig, &duration, "resize-overlay-duration",
                     std::strlen("resize-overlay-duration"));
  const auto grid = ghostty_surface_size(m_surface);
  m_resizeOverlay->setText(
      QStringLiteral("%1 x %2").arg(grid.columns).arg(grid.rows));
  m_resizeOverlay->adjustSize();
  const QByteArrayView pos(position);
  const int dx = std::max(0, contentsRect().width() - m_resizeOverlay->width());
  const int dy = std::max(0, height() - m_resizeOverlay->height());
  const int x = pos.endsWith("left") ? 0 : pos.endsWith("right") ? dx : dx / 2;
  const int y = pos.startsWith("top") ? 0 : pos.startsWith("bottom") ? dy : dy / 2;
  m_resizeOverlay->move(x, y);
  m_resizeOverlay->raise();
  m_resizeOverlay->show();
  m_resizeTimer->start(static_cast<int>(std::min<uint64_t>(
      duration / 1000000, std::numeric_limits<int>::max())));
}

void TerminalWidget::keyPressEvent(QKeyEvent* event) {
  const ghostty_input_action_e action =
      event->isAutoRepeat() ? GHOSTTY_ACTION_REPEAT : GHOSTTY_ACTION_PRESS;
  const bool handled = sendKey(event, action);
  if (handled || event->key() == Qt::Key_Tab ||
      event->key() == Qt::Key_Backtab) {
    event->accept();
    return;
  }
  QOpenGLWidget::keyPressEvent(event);
}

void TerminalWidget::keyReleaseEvent(QKeyEvent* event) {
  if (!ghosttyShouldSendKeyRelease(*event)) {
    event->accept();
    return;
  }
  if (sendKey(event, GHOSTTY_ACTION_RELEASE)) {
    event->accept();
  } else {
    QOpenGLWidget::keyReleaseEvent(event);
  }
}

void TerminalWidget::inputMethodEvent(QInputMethodEvent* event) {
  if (m_surface == nullptr) {
    return;
  }

  const QByteArray preedit = event->preeditString().toUtf8();
  m_composing = !preedit.isEmpty();
  ghostty_surface_preedit(m_surface, preedit.constData(),
                          static_cast<uintptr_t>(preedit.size()));

  const QByteArray commit = event->commitString().toUtf8();
  if (!commit.isEmpty()) {
    ghostty_surface_text(m_surface, commit.constData(),
                         static_cast<uintptr_t>(commit.size()));
  }
  event->accept();
}

QVariant TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const {
  if (query == Qt::ImCursorRectangle && m_surface != nullptr) {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
    ghostty_surface_ime_point(m_surface, &x, &y, &width, &height);
    const qreal scale = std::max<qreal>(1.0, devicePixelRatioF());
    return QRectF(x / scale, y / scale, width / scale, height / scale);
  }

  return QOpenGLWidget::inputMethodQuery(query);
}

void TerminalWidget::mouseMoveEvent(QMouseEvent* event) {
  if (m_focusFollowsMouse && !hasFocus()) {
    setFocus(Qt::MouseFocusReason);
  }
  sendMousePosition(event->position(), event->modifiers());
  event->accept();
}

static QByteArray droppedFiles(const QDropEvent* event) {
  if (!(event->possibleActions() & Qt::CopyAction)) {
    return {};
  }

  const QMimeData* mime = event->mimeData();
  QList<QUrl> urls = mime->urls();
  // Dolphin also offers a URI list when Qt can't use the Documents portal.
  const auto kdeList = QStringLiteral("application/x-kde4-urilist");
  if (urls.isEmpty() && mime->hasFormat(kdeList)) {
    QMimeData fallback;
    fallback.setData(QStringLiteral("text/uri-list"), mime->data(kdeList));
    urls = fallback.urls();
  }

  QByteArrayList paths;
  for (const QUrl& url : urls) {
    if (!url.isLocalFile() || !url.host().isEmpty()) {
      return {};
    }
    const QString path = url.toLocalFile();
    if (!path.startsWith('/') ||
        std::any_of(path.begin(), path.end(), [](QChar c) {
          return c.category() == QChar::Other_Control;
        })) {
      return {};
    }
    // Keep each path a single shell argument and never submit the command.
    paths.append("'" + path.toUtf8().replace("'", "'\\''") + "'");
  }
  return paths.join(' ');
}

void TerminalWidget::dragEnterEvent(QDragEnterEvent* event) {
  if (m_surface && !droppedFiles(event).isEmpty()) {
    event->setDropAction(Qt::CopyAction);
    event->accept();
  }
}

void TerminalWidget::dropEvent(QDropEvent* event) {
  const QByteArray text = droppedFiles(event);
  if (m_surface && !text.isEmpty()) {
    event->setDropAction(Qt::CopyAction);
    event->accept();
    setFocus(Qt::MouseFocusReason);
    ghostty_surface_paste_text(m_surface, text.constData(), text.size());
  }
}

void TerminalWidget::mousePressEvent(QMouseEvent* event) {
  const QWidget* focus = QApplication::focusWidget();
  const bool hadFocus =
      hasFocus() || focus == this || (focus != nullptr && isAncestorOf(focus));
  if (event->button() == Qt::LeftButton) {
    m_suppressLeftMouseRelease = !hadFocus;
  } else if (event->button() == Qt::RightButton) {
    m_contextMenuPending = false;
  }
  setFocus(Qt::MouseFocusReason);

  if (event->button() == Qt::LeftButton && !hadFocus) {
    event->accept();
    return;
  }
  if (m_surface != nullptr) {
    sendMousePosition(event->position(), event->modifiers());
    const bool consumed = ghostty_surface_mouse_button(
        m_surface, GHOSTTY_MOUSE_PRESS, mouseButton(event->button()),
        modifiers(event->modifiers()));
    if (event->button() == Qt::RightButton && !consumed) {
      m_contextMenuPosition = event->globalPosition().toPoint();
      m_contextMenuPending = true;
    }
  }
  event->accept();
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && m_suppressLeftMouseRelease) {
    m_suppressLeftMouseRelease = false;
    event->accept();
    return;
  }
  if (m_surface != nullptr) {
    sendMousePosition(event->position(), event->modifiers());
    ghostty_surface_mouse_button(m_surface, GHOSTTY_MOUSE_RELEASE,
                                 mouseButton(event->button()),
                                 modifiers(event->modifiers()));
  }
  if (event->button() == Qt::RightButton && m_contextMenuPending) {
    m_contextMenuPending = false;
    m_contextMenu->popup(m_contextMenuPosition);
  }
  event->accept();
}

void TerminalWidget::wheelEvent(QWheelEvent* event) {
  if (m_surface == nullptr) {
    return;
  }

  const QPoint pixel = event->pixelDelta();
  const bool precise = !pixel.isNull();
  const QPointF delta =
      precise ? QPointF(pixel) : QPointF(event->angleDelta()) / 120.0;
  const ghostty_input_scroll_mods_t scrollMods = precise ? 1 : 0;
  ghostty_surface_mouse_scroll(m_surface, delta.x(), delta.y(), scrollMods);
  event->accept();
}

void TerminalWidget::leaveEvent(QEvent* event) {
  if (m_surface != nullptr && QGuiApplication::mouseButtons() == Qt::NoButton) {
    ghostty_surface_mouse_pos(m_surface, -1, -1,
                              modifiers(QGuiApplication::keyboardModifiers()));
  }
  QOpenGLWidget::leaveEvent(event);
}

void TerminalWidget::focusInEvent(QFocusEvent* event) {
  setBellIndicators(false, false);
  scheduleSurfaceFocus(true);
  updateSplitShade();
  emit focused();
  QOpenGLWidget::focusInEvent(event);
}

void TerminalWidget::focusOutEvent(QFocusEvent* event) {
  scheduleSurfaceFocus(false);
  updateSplitShade();
  QOpenGLWidget::focusOutEvent(event);
}

bool TerminalWidget::focusNextPrevChild(bool) {
  // Tab and Backtab are terminal input, not Qt focus traversal.
  return false;
}

void TerminalWidget::showEvent(QShowEvent* event) {
  if (m_surface != nullptr) {
    ghostty_surface_set_occlusion(m_surface, true);
  }
  QOpenGLWidget::showEvent(event);
}

void TerminalWidget::hideEvent(QHideEvent* event) {
  if (m_surface != nullptr) {
    ghostty_surface_set_occlusion(m_surface, false);
  }
  QOpenGLWidget::hideEvent(event);
}

bool TerminalWidget::event(QEvent* event) {
  if (event->type() == QEvent::DevicePixelRatioChange && m_surface != nullptr) {
    syncSurfaceMetrics();
  }
  return QOpenGLWidget::event(event);
}

bool TerminalWidget::eventFilter(QObject* watched, QEvent* event) {
  if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
    auto* key = static_cast<QKeyEvent*>(event);
    if (key->key() == Qt::Key_V &&
        key->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier)) {
      m_searchEdit->paste();
      return true;
    }
    if (key->key() == Qt::Key_Escape) {
      runBindingAction(QStringLiteral("end_search"));
      return true;
    }
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
      runBindingAction(key->modifiers().testFlag(Qt::ShiftModifier)
                           ? QStringLiteral("navigate_search:previous")
                           : QStringLiteral("navigate_search:next"));
      return true;
    }
  }
  return QOpenGLWidget::eventFilter(watched, event);
}

void TerminalWidget::cleanupContext() {
  if (context() == nullptr) {
    return;
  }

  makeCurrent();
  if (m_frameTexture != 0) {
    context()->functions()->glDeleteTextures(1, &m_frameTexture);
    m_frameTexture = 0;
  }
  m_blitter.reset();
  doneCurrent();
}

void TerminalWidget::createSurface() {
  m_config.platform_tag = GHOSTTY_PLATFORM_OPENGL;
  m_config.userdata = this;
  m_config.scale_factor = devicePixelRatioF();
  m_config.working_directory = m_workingDirectoryUtf8.isEmpty()
                                   ? nullptr
                                   : m_workingDirectoryUtf8.constData();
  m_config.command =
      m_commandUtf8.isEmpty() ? nullptr : m_commandUtf8.constData();
  m_config.initial_input =
      m_initialInputUtf8.isEmpty() ? nullptr : m_initialInputUtf8.constData();

  // A current GLX context prevents Ghostty from binding its EGL context.
  doneCurrent();
  m_surface = ghostty_surface_new(m_app->handle(), &m_config);
  makeCurrent();
  if (m_surface == nullptr) {
    qCritical("Failed to create Ghostty OpenGL surface");
    return;
  }

  // The renderer exports DMABUFs only when we say we can import them.
  m_dmabufUnusable = qEnvironmentVariableIntValue("QHOSTTY_CPU_PRESENT") == 1 ||
                     context() == nullptr ||
                     context()->nativeInterface<QNativeInterface::QEGLContext>() ==
                         nullptr;
  if (m_dmabufUnusable) {
    ghostty_surface_use_memory_frames(m_surface);
  }
}

void TerminalWidget::destroySurface() {
  if (m_surface == nullptr) {
    return;
  }

  ghostty_surface_free(m_surface);
  m_surface = nullptr;
}

void TerminalWidget::presentFrame() {
  ghostty_frame_s frame{};
  if (!ghostty_surface_frame(m_surface, &frame)) {
    return;
  }

  bool presented = false;
  if (frame.kind == GHOSTTY_FRAME_DMABUF) {
    presented = importDmabuf(frame);
    if (!presented && !m_dmabufUnusable) {
      qWarning("Failed to import a Ghostty DMABUF; using CPU presentation");
      m_dmabufUnusable = true;
      ghostty_surface_use_memory_frames(m_surface);
      ghostty_surface_refresh(m_surface);
    }
  } else if (frame.kind == GHOSTTY_FRAME_MEMORY && frame.pixels != nullptr) {
    uploadPixels(frame);
    presented = true;
  }

  if (presented) {
    static bool loggedDmabuf = false;
    static bool loggedMemory = false;
    bool& logged = frame.kind == GHOSTTY_FRAME_DMABUF ? loggedDmabuf : loggedMemory;
    if (!logged) {
      logged = true;
      qInfo("Presenting Ghostty frames via %s (%ux%u)",
            frame.kind == GHOSTTY_FRAME_DMABUF ? "DMABUF import"
                                               : "CPU pixel upload",
            frame.width, frame.height);
    }
    m_frameSize = QSize(static_cast<int>(frame.width),
                        static_cast<int>(frame.height));
  }
}

void TerminalWidget::uploadPixels(const ghostty_frame_s& frame) {
  QOpenGLFunctions* gl = context()->functions();
  const bool created = m_frameTexture == 0;
  if (created) {
    gl->glGenTextures(1, &m_frameTexture);
  }
  gl->glBindTexture(GL_TEXTURE_2D, m_frameTexture);
  const auto width = static_cast<GLsizei>(frame.width);
  const auto height = static_cast<GLsizei>(frame.height);
  if (created || !m_memoryTexture || m_frameSize != QSize(width, height)) {
    m_memoryTexture = true;
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, frame.pixels);
  } else {
    gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA,
                        GL_UNSIGNED_BYTE, frame.pixels);
  }
  gl->glBindTexture(GL_TEXTURE_2D, 0);
}

bool TerminalWidget::importDmabuf(const ghostty_frame_s& frame) {
  if (m_dmabufUnusable) {
    return false;
  }
  const auto* egl = context()->nativeInterface<QNativeInterface::QEGLContext>();
  if (egl == nullptr || frame.plane_count == 0 || frame.plane_count > 4) {
    return false;
  }

  using EglImageTargetTexture2D = void (*)(GLenum, void*);
  static const auto imageTargetTexture2D =
      reinterpret_cast<EglImageTargetTexture2D>(
          eglGetProcAddress("glEGLImageTargetTexture2DOES"));
  if (imageTargetTexture2D == nullptr) {
    return false;
  }

  // Per-plane attribute names, in plane order.
  static constexpr EGLint planeAttribs[4][5] = {
      {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT,
       EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT,
       EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT,
       EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT,
       EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT,
       EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT,
       EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
      {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT,
       EGL_DMA_BUF_PLANE3_PITCH_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT,
       EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
  };

  std::vector<EGLAttrib> attribs = {
      EGL_WIDTH,
      static_cast<EGLAttrib>(frame.width),
      EGL_HEIGHT,
      static_cast<EGLAttrib>(frame.height),
      EGL_LINUX_DRM_FOURCC_EXT,
      static_cast<EGLAttrib>(frame.fourcc),
  };
  for (uint32_t i = 0; i < frame.plane_count; ++i) {
    const EGLint* names = planeAttribs[i];
    attribs.insert(attribs.end(),
                   {names[0], frame.fds[i], names[1], frame.offsets[i],
                    names[2], frame.strides[i], names[3],
                    static_cast<EGLAttrib>(frame.modifier & 0xffffffffu),
                    names[4], static_cast<EGLAttrib>(frame.modifier >> 32)});
  }
  attribs.push_back(EGL_NONE);

  EGLImage image = eglCreateImage(egl->display(), EGL_NO_CONTEXT,
                                  EGL_LINUX_DMA_BUF_EXT, nullptr,
                                  attribs.data());
  if (image == EGL_NO_IMAGE) {
    return false;
  }

  QOpenGLFunctions* gl = context()->functions();
  if (m_frameTexture == 0) {
    gl->glGenTextures(1, &m_frameTexture);
  }
  gl->glBindTexture(GL_TEXTURE_2D, m_frameTexture);
  gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  imageTargetTexture2D(GL_TEXTURE_2D, image);
  m_memoryTexture = false;
  gl->glBindTexture(GL_TEXTURE_2D, 0);

  // The texture keeps its own reference to the buffer.
  eglDestroyImage(egl->display(), image);
  return gl->glGetError() == GL_NO_ERROR;
}

void TerminalWidget::syncSurfaceMetrics() {
  if (m_surface == nullptr) {
    return;
  }

  const qreal scale = std::max<qreal>(1.0, devicePixelRatioF());
  ghostty_surface_set_content_scale(m_surface, scale, scale);
  ghostty_surface_set_size(m_surface, qRound(contentsRect().width() * scale),
                           qRound(height() * scale));
}

bool TerminalWidget::sendKey(QKeyEvent* event, ghostty_input_action_e action) {
  if (m_surface == nullptr) {
    return false;
  }

  int modifierBits = modifiers(event->modifiers());
  switch (event->nativeScanCode()) {
    case 0x3e:
      modifierBits |= GHOSTTY_MODS_SHIFT_RIGHT;
      break;
    case 0x69:
      modifierBits |= GHOSTTY_MODS_CTRL_RIGHT;
      break;
    case 0x6c:
      modifierBits |= GHOSTTY_MODS_ALT_RIGHT;
      break;
    case 0x86:
      modifierBits |= GHOSTTY_MODS_SUPER_RIGHT;
      break;
    default:
      break;
  }

  const uint32_t unshifted = m_app->keyboardLayout().unshiftedCodepoint(*event);
  const QByteArray text = ghosttyKeyText(*event, unshifted);

  int consumedBits = GHOSTTY_MODS_NONE;
  const std::u32string codepoints = QString::fromUtf8(text).toStdU32String();
  if (event->modifiers().testFlag(Qt::ShiftModifier) && unshifted != 0 &&
      !codepoints.empty() && codepoints.front() != unshifted) {
    consumedBits |= GHOSTTY_MODS_SHIFT;
  }

  ghostty_input_key_s key{};
  key.action = action;
  key.mods = static_cast<ghostty_input_mods_e>(modifierBits);
  key.consumed_mods = static_cast<ghostty_input_mods_e>(consumedBits);
  key.keycode = event->nativeScanCode();
  key.text = text.isEmpty() ? nullptr : text.constData();
  key.unshifted_codepoint = unshifted;
  key.composing = m_composing;
  key.logical_key = ghosttyLogicalKey(*event);
  return ghostty_surface_key(m_surface, key);
}

void TerminalWidget::sendMousePosition(
    const QPointF& position,
    Qt::KeyboardModifiers keyboardModifiers) {
  if (m_surface != nullptr) {
    const QPointF surfacePosition =
        ghosttySurfaceMousePosition(position, devicePixelRatioF());
    ghostty_surface_mouse_pos(m_surface, surfacePosition.x(),
                              surfacePosition.y(),
                              modifiers(keyboardModifiers));
  }
}

void TerminalWidget::setMouseShape(ghostty_action_mouse_shape_e shape) {
  m_mouseShape = shape;
  applyMouseCursor();
}

void TerminalWidget::setMouseVisible(bool visible) {
  m_mouseVisible = visible;
  applyMouseCursor();
}

void TerminalWidget::applyMouseCursor() {
  if (!m_mouseVisible) {
    setCursor(Qt::BlankCursor);
    return;
  }

  switch (m_mouseShape) {
    case GHOSTTY_MOUSE_SHAPE_HELP:
      setCursor(Qt::WhatsThisCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_POINTER:
    case GHOSTTY_MOUSE_SHAPE_ZOOM_IN:
    case GHOSTTY_MOUSE_SHAPE_ZOOM_OUT:
      setCursor(Qt::PointingHandCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_PROGRESS:
      setCursor(Qt::BusyCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_WAIT:
      setCursor(Qt::WaitCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_CELL:
    case GHOSTTY_MOUSE_SHAPE_CROSSHAIR:
      setCursor(Qt::CrossCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_TEXT:
    case GHOSTTY_MOUSE_SHAPE_VERTICAL_TEXT:
      setCursor(Qt::IBeamCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_ALIAS:
      setCursor(Qt::DragLinkCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_COPY:
      setCursor(Qt::DragCopyCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_MOVE:
    case GHOSTTY_MOUSE_SHAPE_ALL_SCROLL:
      setCursor(Qt::SizeAllCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_NOT_ALLOWED:
    case GHOSTTY_MOUSE_SHAPE_NO_DROP:
      setCursor(Qt::ForbiddenCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_GRAB:
      setCursor(Qt::OpenHandCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_GRABBING:
      setCursor(Qt::ClosedHandCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_E_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_W_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_EW_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_COL_RESIZE:
      setCursor(Qt::SizeHorCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_N_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_S_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NS_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_ROW_RESIZE:
      setCursor(Qt::SizeVerCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_NE_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_SW_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NESW_RESIZE:
      setCursor(Qt::SizeBDiagCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_NW_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_SE_RESIZE:
    case GHOSTTY_MOUSE_SHAPE_NWSE_RESIZE:
      setCursor(Qt::SizeFDiagCursor);
      break;
    case GHOSTTY_MOUSE_SHAPE_DEFAULT:
    case GHOSTTY_MOUSE_SHAPE_CONTEXT_MENU:
    default:
      setCursor(Qt::ArrowCursor);
      break;
  }
}

void TerminalWidget::scheduleSurfaceFocus(bool focused) {
  m_pendingSurfaceFocus = focused;
  if (m_focusUpdateScheduled) {
    return;
  }
  m_focusUpdateScheduled = true;
  QTimer::singleShot(0, this, [this]() {
    m_focusUpdateScheduled = false;
    if (!m_pendingSurfaceFocus.has_value()) {
      return;
    }
    const bool focused = m_pendingSurfaceFocus.value();
    m_pendingSurfaceFocus.reset();
    if (m_surface != nullptr) {
      ghostty_surface_set_focus(m_surface, focused);
    }
  });
}

bool TerminalWidget::runBindingAction(const QString& action) {
  if (m_surface == nullptr) {
    return false;
  }
  const QByteArray bytes = action.toUtf8();
  return ghostty_surface_binding_action(m_surface, bytes.constData(),
                                        static_cast<uintptr_t>(bytes.size()));
}

void TerminalWidget::showSearch(const char* needle) {
  if (needle != nullptr && *needle != '\0') {
    const QSignalBlocker blocker(m_searchEdit);
    m_searchEdit->setText(QString::fromUtf8(needle));
  }
  m_searchTotal = -1;
  m_searchSelected = -1;
  updateSearchCount();
  m_searchFrame->show();
  m_searchFrame->raise();
  layoutOverlays();
  m_searchEdit->setFocus(Qt::ShortcutFocusReason);
  m_searchEdit->selectAll();
  if (!m_searchEdit->text().isEmpty()) {
    runBindingAction(QStringLiteral("search:") + m_searchEdit->text());
  }
}

void TerminalWidget::updateSearchCount() {
  if (m_searchSelected >= 0 && m_searchTotal >= 0) {
    m_searchCount->setText(
        tr("%1/%2").arg(m_searchSelected + 1).arg(m_searchTotal));
  } else if (m_searchTotal >= 0) {
    m_searchCount->setText(tr("0/%1").arg(m_searchTotal));
  } else {
    m_searchCount->clear();
  }
  layoutOverlays();
}

void TerminalWidget::updateProgress(
    const ghostty_action_progress_report_s& progress) {
  bool enabled = true;
  ghostty_config_get(m_appliedConfig, &enabled, "progress-style",
                     std::strlen("progress-style"));
  if (!enabled || progress.state == GHOSTTY_PROGRESS_STATE_REMOVE) {
    m_progressTimer->stop();
    m_progressBar->hide();
    return;
  }

  QPalette palette = this->palette();
  if (progress.state == GHOSTTY_PROGRESS_STATE_ERROR) {
    palette.setColor(QPalette::Highlight, QColor(210, 55, 55));
  } else if (progress.state == GHOSTTY_PROGRESS_STATE_PAUSE) {
    palette.setColor(QPalette::Highlight, QColor(220, 145, 35));
  }
  m_progressBar->setPalette(palette);
  if (progress.state == GHOSTTY_PROGRESS_STATE_INDETERMINATE ||
      (progress.progress < 0 &&
       progress.state != GHOSTTY_PROGRESS_STATE_PAUSE)) {
    m_progressBar->setRange(0, 0);
  } else {
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(progress.progress < 0
                                ? 100
                                : std::clamp<int>(progress.progress, 0, 100));
  }
  m_progressBar->show();
  m_progressBar->raise();
  m_progressTimer->start();
  layoutOverlays();
}

void TerminalWidget::ringBell() {
  // Bit order of Ghostty's packed Config.BellFeatures.
  enum : unsigned { System = 1, Audio = 2, Attention = 4, Title = 8, Border = 16 };
  unsigned features = Attention | Title;
  ghostty_config_get(m_appliedConfig, &features, "bell-features",
                     std::strlen("bell-features"));
  if (features & System) {
    QApplication::beep();
  }
  if ((features & Attention) && !window()->isActiveWindow()) {
    QApplication::alert(window());
  }
#ifdef QT_MULTIMEDIA_LIB
  ghostty_config_path_s path{};
  if ((features & Audio) &&
      ghostty_config_get(m_appliedConfig, &path, "bell-audio-path",
                         std::strlen("bell-audio-path"))) {
    double volume = 0.5;
    ghostty_config_get(m_appliedConfig, &volume, "bell-audio-volume",
                       std::strlen("bell-audio-volume"));
    auto* player = findChild<QMediaPlayer*>();
    if (!player) {
      player = new QMediaPlayer(this);
      player->setAudioOutput(new QAudioOutput(player));
    }
    player->audioOutput()->setVolume(static_cast<float>(volume));
    player->setSource(QUrl::fromLocalFile(QString::fromUtf8(path.path)));
    player->play();
  }
#endif
  if (!hasFocus()) {
    setBellIndicators(features & Title, features & Border);
  }
  emit bellRang();
}

void TerminalWidget::setBellIndicators(bool title, bool border) {
  if (border && !m_bellBorder) {
    m_bellBorder = new QFrame(this);
    m_bellBorder->setObjectName(QStringLiteral("qhostty-bell-border"));
    m_bellBorder->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_bellBorder->setStyleSheet(QStringLiteral("border: 2px solid palette(highlight);"));
    m_bellBorder->setGeometry(contentsRect());
  }
  if (m_bellBorder) {
    m_bellBorder->setVisible(border);
  }
  if (m_bellTitle != title) {
    m_bellTitle = title;
    emit bellTitleChanged();
  }
}

void TerminalWidget::commandFinished(
    const ghostty_action_command_finished_s& command) {
  const bool notifyNext = m_notifyNextCommandAction->isChecked();
  if (notifyNext) {
    m_notifyNextCommandAction->setChecked(false);
  }

  const char* modeValue = nullptr;
  if (!ghostty_config_get(m_appliedConfig, static_cast<void*>(&modeValue),
                          "notify-on-command-finish",
                          std::strlen("notify-on-command-finish")) ||
      modeValue == nullptr) {
    return;
  }
  const QByteArray mode(modeValue);
  const QWidget* focus = QApplication::focusWidget();
  const bool surfaceFocused =
      focus == this || (focus != nullptr && isAncestorOf(focus));
  if (!notifyNext &&
      (mode == "never" || (mode == "unfocused" && surfaceFocused))) {
    return;
  }

  uint64_t threshold = 0;
  ghostty_config_get(m_appliedConfig, &threshold,
                     "notify-on-command-finish-after",
                     std::strlen("notify-on-command-finish-after"));
  if (command.duration <= threshold) {
    return;
  }

  uint32_t configuredActions = 0;
  ghostty_config_get(m_appliedConfig, &configuredActions,
                     "notify-on-command-finish-action",
                     std::strlen("notify-on-command-finish-action"));
  if ((configuredActions & 1U) != 0) {
    ringBell();
  }
  if ((configuredActions & 2U) == 0) {
    return;
  }

  const QString title = command.exit_code < 0    ? tr("Command Finished")
                        : command.exit_code == 0 ? tr("Command Succeeded")
                                                 : tr("Command Failed");
  const double seconds = static_cast<double>(command.duration) / 1.0e9;
  QString elapsed;
  if (seconds >= 3600) {
    elapsed = tr("%1 h").arg(seconds / 3600, 0, 'f', 1);
  } else if (seconds >= 60) {
    elapsed = tr("%1 min").arg(seconds / 60, 0, 'f', 1);
  } else if (seconds >= 1) {
    elapsed = tr("%1 s").arg(seconds, 0, 'f', 1);
  } else {
    elapsed = tr("%1 ms").arg(command.duration / 1000000);
  }
  const QString body = command.exit_code < 0
                           ? tr("Command took %1.").arg(elapsed)
                           : tr("Command took %1 and exited with code %2.")
                                 .arg(elapsed)
                                 .arg(command.exit_code);
  m_app->sendNotification(title, body, this);
}

void TerminalWidget::updateScrollbarPalette() {
  QPalette palette = m_scrollBar->palette();
  const auto setColor = [&](QPalette::ColorRole role, const char* key) {
    ghostty_config_color_s color{};
    if (ghostty_config_get(m_appliedConfig, &color, key, std::strlen(key))) {
      palette.setColor(role, QColor(color.r, color.g, color.b));
    }
  };
  setColor(QPalette::Window, "background");
  setColor(QPalette::WindowText, "foreground");
  m_scrollBar->setPalette(palette);
}

void TerminalWidget::updateScrollbar(
    const ghostty_action_scrollbar_s& scrollbar) {
  const char* mode = nullptr;
  if (ghostty_config_get(m_appliedConfig, static_cast<void*>(&mode),
                         "scrollbar", std::strlen("scrollbar")) &&
      mode != nullptr && QByteArray(mode) == "never") {
    m_scrollMaximum = 0;
    m_scrollBar->hide();
    layoutOverlays();
    return;
  }

  m_scrollMaximum =
      scrollbar.total > scrollbar.len ? scrollbar.total - scrollbar.len : 0;
  const uint64_t displayMaximum =
      std::min<uint64_t>(m_scrollMaximum, std::numeric_limits<int>::max());
  const int displayValue = m_scrollMaximum == 0
                               ? 0
                               : static_cast<int>(std::llround(
                                     static_cast<double>(scrollbar.offset) /
                                     static_cast<double>(m_scrollMaximum) *
                                     static_cast<double>(displayMaximum)));
  const int pageStep =
      scrollbar.total == 0
          ? 1
          : std::max(1, static_cast<int>(
                            std::llround(static_cast<double>(scrollbar.len) /
                                         static_cast<double>(scrollbar.total) *
                                         static_cast<double>(displayMaximum))));

  const QSignalBlocker blocker(m_scrollBar);
  m_scrollBar->setRange(0, static_cast<int>(displayMaximum));
  m_scrollBar->setPageStep(pageStep);
  m_scrollBar->setValue(displayValue);
  m_scrollBar->setVisible(m_scrollMaximum > 0);
  layoutOverlays();
}

void TerminalWidget::updateKeyState() {
  QStringList state;
  if (!m_keyTables.isEmpty()) {
    state.append(tr("Table: %1").arg(m_keyTables.join(QStringLiteral(", "))));
  }
  if (!m_keySequence.isEmpty()) {
    state.append(tr("Sequence: %1").arg(m_keySequence.join(QLatin1Char(' '))));
  }
  m_keyStateBadge->setText(state.join(QStringLiteral("  ")));
  m_keyStateBadge->setVisible(!state.isEmpty());
  layoutOverlays();
}

void TerminalWidget::setSplit(bool split) {
  m_split = split;
  updateSplitShade();
}

void TerminalWidget::updateSplitShade() {
  if (!m_split || hasFocus() || !m_searchFrame->isHidden()) {
    m_splitShade->hide();
    return;
  }
  double opacity = 1.0;
  ghostty_config_get(m_appliedConfig, &opacity, "unfocused-split-opacity",
                     sizeof("unfocused-split-opacity") - 1);
  ghostty_config_color_s fill{};
  if (!ghostty_config_get(m_appliedConfig, &fill, "unfocused-split-fill",
                          sizeof("unfocused-split-fill") - 1)) {
    ghostty_config_get(m_appliedConfig, &fill, "background",
                       sizeof("background") - 1);
  }
  QColor color(fill.r, fill.g, fill.b);
  color.setAlphaF(1.0 - opacity);
  QPalette palette = m_splitShade->palette();
  palette.setColor(QPalette::Window, color);
  m_splitShade->setPalette(palette);
  m_splitShade->setGeometry(contentsRect());
  m_splitShade->setVisible(opacity < 1.0);
}

void TerminalWidget::layoutOverlays() {
  const int scrollWidth = m_scrollBar != nullptr && !m_scrollBar->isHidden()
                              ? m_scrollBar->sizeHint().width()
                              : 0;
  if (contentsMargins().right() != scrollWidth) {
    setContentsMargins(0, 0, scrollWidth, 0);
    syncSurfaceMetrics();
    update();
  }
  m_splitShade->setGeometry(contentsRect());
  if (m_bellBorder) {
    m_bellBorder->setGeometry(contentsRect());
  }
  if (m_progressBar != nullptr) {
    m_progressBar->setGeometry(0, 0, std::max(0, width() - scrollWidth), 4);
  }
  if (m_scrollBar != nullptr) {
    m_scrollBar->setGeometry(std::max(0, width() - scrollWidth), 0, scrollWidth,
                             height());
    m_scrollBar->raise();
  }
  if (m_searchFrame != nullptr) {
    const QSize hint = m_searchFrame->sizeHint().boundedTo(QSize(
        std::max(0, width() - scrollWidth - 16), std::max(0, height() - 16)));
    m_searchFrame->setGeometry(
        std::max(8, width() - scrollWidth - hint.width() - 8), 8, hint.width(),
        hint.height());
  }
  if (m_readonlyBadge != nullptr) {
    const QSize hint = m_readonlyBadge->sizeHint();
    m_readonlyBadge->setGeometry(8, std::max(0, height() - hint.height() - 8),
                                 hint.width(), hint.height());
    m_readonlyBadge->raise();
  }
  if (m_keyStateBadge != nullptr) {
    const QSize hint = m_keyStateBadge->sizeHint();
    m_keyStateBadge->setGeometry(
        std::max(8, width() - scrollWidth - hint.width() - 8),
        std::max(0, height() - hint.height() - 8), hint.width(), hint.height());
    m_keyStateBadge->raise();
  }
  if (m_statusOverlay != nullptr) {
    const int overlayWidth =
        std::min(420, std::max(0, width() - scrollWidth - 32));
    const QSize hint =
        m_statusOverlay->sizeHint().boundedTo(QSize(overlayWidth, height()));
    m_statusOverlay->setGeometry((width() - scrollWidth - overlayWidth) / 2,
                                 (height() - hint.height()) / 2, overlayWidth,
                                 hint.height());
    m_statusOverlay->raise();
  }
}

ghostty_input_mods_e TerminalWidget::modifiers(
    Qt::KeyboardModifiers keyboardModifiers) {
  int result = GHOSTTY_MODS_NONE;
  if (keyboardModifiers.testFlag(Qt::ShiftModifier)) {
    result |= GHOSTTY_MODS_SHIFT;
  }
  if (keyboardModifiers.testFlag(Qt::ControlModifier)) {
    result |= GHOSTTY_MODS_CTRL;
  }
  if (keyboardModifiers.testFlag(Qt::AltModifier)) {
    result |= GHOSTTY_MODS_ALT;
  }
  if (keyboardModifiers.testFlag(Qt::MetaModifier)) {
    result |= GHOSTTY_MODS_SUPER;
  }
  return static_cast<ghostty_input_mods_e>(result);
}

ghostty_input_mouse_button_e TerminalWidget::mouseButton(
    Qt::MouseButton button) {
  switch (button) {
    case Qt::LeftButton:
      return GHOSTTY_MOUSE_LEFT;
    case Qt::RightButton:
      return GHOSTTY_MOUSE_RIGHT;
    case Qt::MiddleButton:
      return GHOSTTY_MOUSE_MIDDLE;
    case Qt::BackButton:
      return GHOSTTY_MOUSE_FOUR;
    case Qt::ForwardButton:
      return GHOSTTY_MOUSE_FIVE;
    case Qt::TaskButton:
      return GHOSTTY_MOUSE_SIX;
    case Qt::ExtraButton4:
      return GHOSTTY_MOUSE_SEVEN;
    case Qt::ExtraButton5:
      return GHOSTTY_MOUSE_EIGHT;
    case Qt::ExtraButton6:
      return GHOSTTY_MOUSE_NINE;
    case Qt::ExtraButton7:
      return GHOSTTY_MOUSE_TEN;
    case Qt::ExtraButton8:
      return GHOSTTY_MOUSE_ELEVEN;
    default:
      return GHOSTTY_MOUSE_UNKNOWN;
  }
}
