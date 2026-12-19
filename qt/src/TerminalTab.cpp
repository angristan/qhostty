#include "TerminalTab.h"

#include "GhosttyApp.h"
#include "SplitAlgorithms.h"
#include "TerminalWidget.h"

#include <QBoxLayout>
#include <QMessageBox>
#include <QSplitter>

TerminalTab::TerminalTab(GhosttyApp* app,
                         QWidget* parent,
                         const ghostty_surface_config_s* baseConfig)
    : QWidget(parent), m_app(app), m_layout(new QVBoxLayout(this)) {
  m_layout->setContentsMargins(0, 0, 0, 0);
  m_layout->setSpacing(0);

  auto* terminal = new TerminalWidget(app, this, baseConfig);
  m_layout->addWidget(terminal);
  connectTerminal(terminal);
  setActive(terminal);
}

QList<TerminalWidget*> TerminalTab::terminals() const {
  return findChildren<TerminalWidget*>(Qt::FindChildrenRecursively);
}

QString TerminalTab::title() const {
  QString text = m_titleOverride;
  if (text.isEmpty()) {
    text = m_active && !m_active->title().isEmpty() ? m_active->title()
                                                    : tr("Terminal");
  }
  for (auto* pane : terminals()) {
    if (pane->hasBellTitle()) {
      return QStringLiteral("🔔 ") + text;
    }
  }
  return text;
}

void TerminalTab::setTitleOverride(const QString& title) {
  m_titleOverride = title;
  emit titleChanged(this->title());
}

bool TerminalTab::present(TerminalWidget* terminal) {
  if (terminal == nullptr || !terminals().contains(terminal)) {
    return false;
  }
  setActive(terminal);
  terminal->setFocus(Qt::OtherFocusReason);
  return true;
}

TerminalWidget* TerminalTab::newSplit(
    TerminalWidget* source,
    ghostty_action_split_direction_e direction) {
  if (source == nullptr) {
    source = m_active;
  }
  if (source == nullptr) {
    return nullptr;
  }

  ghostty_surface_config_s config =
      source->inheritedConfig(GHOSTTY_SURFACE_CONTEXT_SPLIT);
  auto* terminal = new TerminalWidget(m_app, nullptr, &config);
  source->freeInheritedConfig(config);
  connectTerminal(terminal);

  const bool horizontal = direction == GHOSTTY_SPLIT_DIRECTION_LEFT ||
                          direction == GHOSTTY_SPLIT_DIRECTION_RIGHT;
  const bool before = direction == GHOSTTY_SPLIT_DIRECTION_LEFT ||
                      direction == GHOSTTY_SPLIT_DIRECTION_UP;
  const Qt::Orientation orientation =
      horizontal ? Qt::Horizontal : Qt::Vertical;

  if (auto* parentSplitter = qobject_cast<QSplitter*>(source->parentWidget());
      parentSplitter != nullptr &&
      parentSplitter->orientation() == orientation) {
    const int sourceIndex = parentSplitter->indexOf(source);
    auto sizes = parentSplitter->sizes();
    const int available =
        qMax(2, sizes[sourceIndex] - parentSplitter->handleWidth());
    const int index = before ? sourceIndex : sourceIndex + 1;
    sizes[sourceIndex] = available / 2;
    sizes.insert(index, available - available / 2);
    parentSplitter->insertWidget(index, terminal);
    parentSplitter->setSizes(sizes);
  } else {
    const int extent = horizontal ? source->width() : source->height();
    auto* splitter = new QSplitter(orientation);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(1);

    if (auto* parentSplitter =
            qobject_cast<QSplitter*>(source->parentWidget())) {
      const int sourceIndex = parentSplitter->indexOf(source);
      parentSplitter->replaceWidget(sourceIndex, splitter);
    } else {
      m_layout->replaceWidget(source, splitter);
    }

    if (before) {
      splitter->addWidget(terminal);
      splitter->addWidget(source);
    } else {
      splitter->addWidget(source);
      splitter->addWidget(terminal);
    }
    // Qt clamps each size to the pane minimum, which may only be known
    // for the existing terminal until the new OpenGL surface is realized.
    splitter->setSizes({extent, extent});
  }

  setActive(terminal);
  terminal->setFocus(Qt::ShortcutFocusReason);
  return terminal;
}

bool TerminalTab::closeSurface(TerminalWidget* surface) {
  if (surface == nullptr) {
    return false;
  }

  const QList<TerminalWidget*> all = terminals();
  if (all.size() <= 1) {
    emit closeRequested(this);
    return true;
  }

  // Reparenting during collapse can move Qt focus before we're done.
  auto* active = m_active;
  const bool hadFocus = active != nullptr && active->hasFocus();
  auto* splitter = qobject_cast<QSplitter*>(surface->parentWidget());
  surface->setParent(nullptr);
  surface->deleteLater();
  if (splitter != nullptr) {
    collapseSplitter(splitter);
  }

  const QList<TerminalWidget*> remaining = terminals();
  if (surface->hasBellTitle()) {
    emit titleChanged(title());
  }
  if (remaining.size() == 1) {
    m_zoomed = false;
  }
  setActive(remaining.contains(active) ? active : remaining.constFirst());
  if (hadFocus || active == surface) {
    m_active->setFocus(Qt::OtherFocusReason);
  }
  return true;
}

bool TerminalTab::focusSplit(ghostty_action_goto_split_e direction) {
  const QList<TerminalWidget*> all = terminals();
  if (m_active == nullptr || all.size() < 2) {
    return false;
  }

  const qsizetype currentIndex = all.indexOf(m_active);
  if (direction == GHOSTTY_GOTO_SPLIT_PREVIOUS ||
      direction == GHOSTTY_GOTO_SPLIT_NEXT) {
    const qsizetype delta = direction == GHOSTTY_GOTO_SPLIT_PREVIOUS ? -1 : 1;
    const qsizetype index = (currentIndex + delta + all.size()) % all.size();
    setActive(all.at(index));
    m_active->setFocus(Qt::ShortcutFocusReason);
    return true;
  }

  // Measure the split layout, not the expanded zoomed pane.
  if (m_zoomed) {
    updateZoomVisibility(false);
    // Hidden nested splitters can have a maximum size of zero. Restore
    // their size limits before the parent allocates space to them.
    const auto splitters = findChildren<QSplitter*>();
    for (auto it = splitters.crbegin(); it != splitters.crend(); ++it) {
      (*it)->refresh();
    }
  }
  QList<QRect> panes;
  panes.reserve(all.size());
  for (TerminalWidget* terminal : all) {
    panes.append(QRect(terminal->mapTo(this, QPoint()), terminal->size()));
  }
  const int next = qhostty::directionalNeighbor(
      panes, static_cast<int>(currentIndex), direction);
  if (next < 0) {
    if (m_zoomed) {
      updateZoomVisibility(true);
    }
    return false;
  }
  setActive(all.at(next));
  m_active->setFocus(Qt::ShortcutFocusReason);
  return true;
}

bool TerminalTab::resizeSplit(const ghostty_action_resize_split_s& resize) {
  if (m_active == nullptr || resize.amount == 0) {
    return false;
  }

  const bool horizontal = resize.direction == GHOSTTY_RESIZE_SPLIT_LEFT ||
                          resize.direction == GHOSTTY_RESIZE_SPLIT_RIGHT;
  const Qt::Orientation orientation =
      horizontal ? Qt::Horizontal : Qt::Vertical;

  QWidget* child = m_active;
  auto* splitter = qobject_cast<QSplitter*>(child->parentWidget());
  while (splitter != nullptr && splitter->orientation() != orientation) {
    child = splitter;
    splitter = qobject_cast<QSplitter*>(splitter->parentWidget());
  }
  if (splitter == nullptr) {
    return false;
  }

  QList<int> sizes = splitter->sizes();
  const int index = splitter->indexOf(child);
  const bool positive = resize.direction == GHOSTTY_RESIZE_SPLIT_RIGHT ||
                        resize.direction == GHOSTTY_RESIZE_SPLIT_DOWN;
  if (!qhostty::resizeAdjacent(sizes, index, positive, resize.amount)) {
    return false;
  }
  splitter->setSizes(sizes);
  return true;
}

void TerminalTab::equalizeSplits() {
  for (QSplitter* splitter :
       findChildren<QSplitter*>(Qt::FindChildrenRecursively)) {
    equalizeSplitter(splitter);
  }
}

bool TerminalTab::toggleZoom() {
  if (m_active == nullptr || terminals().size() < 2) {
    return false;
  }

  m_zoomed = !m_zoomed;
  updateZoomVisibility(m_zoomed);
  return true;
}

bool TerminalTab::canClose() const {
  for (TerminalWidget* terminal : terminals()) {
    if (terminal->surface() != nullptr &&
        ghostty_surface_needs_confirm_quit(terminal->surface())) {
      const auto answer = QMessageBox::question(
          const_cast<TerminalTab*>(this), tr("Close tab?"),
          tr("One or more processes are still running in this tab."),
          QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel);
      return answer == QMessageBox::Close;
    }
  }
  return true;
}

void TerminalTab::connectTerminal(TerminalWidget* terminal) {
  connect(terminal, &TerminalWidget::bellTitleChanged, this,
          [this] { emit titleChanged(title()); });
  connect(terminal, &TerminalWidget::focused, this,
          [this, terminal]() { setActive(terminal); });
  connect(terminal, &TerminalWidget::titleChanged, this,
          [this, terminal](const QString&) {
            if (terminal == m_active && m_titleOverride.isEmpty()) {
              emit titleChanged(title());
            }
          });
  connect(terminal, &TerminalWidget::tabTitleChanged, this,
          [this](const QString& title) { setTitleOverride(title); });
  connect(terminal, &TerminalWidget::closeRequested, this,
          [this](TerminalWidget* surface) { closeSurface(surface); });
  connect(terminal, &TerminalWidget::configChanged, this,
          &TerminalTab::configChanged);
}

void TerminalTab::setActive(TerminalWidget* terminal) {
  if (m_active == terminal) {
    return;
  }
  m_active = terminal;
  updateZoomVisibility(m_zoomed);
  emit titleChanged(title());
}

void TerminalTab::collapseSplitter(QSplitter* splitter) {
  if (splitter == nullptr || splitter->count() != 1) {
    return;
  }

  QWidget* remaining = splitter->widget(0);
  remaining->setParent(nullptr);
  if (auto* parentSplitter =
          qobject_cast<QSplitter*>(splitter->parentWidget())) {
    const int index = parentSplitter->indexOf(splitter);
    parentSplitter->replaceWidget(index, remaining);
  } else {
    m_layout->replaceWidget(splitter, remaining);
  }
  splitter->deleteLater();
}

void TerminalTab::equalizeSplitter(QSplitter* splitter) {
  if (splitter != nullptr && splitter->count() > 0) {
    const int extent = splitter->orientation() == Qt::Horizontal
                           ? splitter->width()
                           : splitter->height();
    splitter->setSizes(QList<int>(splitter->count(), extent));
  }
}

void TerminalTab::updateZoomVisibility(bool zoomed) {
  for (auto* splitter : findChildren<QSplitter*>()) {
    splitter->setVisible(!zoomed || splitter->isAncestorOf(m_active));
  }
  for (TerminalWidget* terminal : terminals()) {
    terminal->setVisible(!zoomed || terminal == m_active);
  }
}
