#pragma once

#include <QWidget>

#include <ghostty.h>

class GhosttyApp;
class QBoxLayout;
class QRubberBand;
class QSplitter;
class TerminalWidget;

class TerminalTab final : public QWidget {
  Q_OBJECT

 public:
  explicit TerminalTab(GhosttyApp* app,
                       QWidget* parent = nullptr,
                       const ghostty_surface_config_s* baseConfig = nullptr);

  [[nodiscard]] TerminalWidget* activeTerminal() const { return m_active; }
  [[nodiscard]] QList<TerminalWidget*> terminals() const;
  [[nodiscard]] QString title() const;
  void setTitleOverride(const QString& title);
  bool present(TerminalWidget* terminal);

  TerminalWidget* newSplit(TerminalWidget* source,
                           ghostty_action_split_direction_e direction);
  bool closeSurface(TerminalWidget* surface);
  bool focusSplit(ghostty_action_goto_split_e direction);
  bool resizeSplit(const ghostty_action_resize_split_s& resize);
  void equalizeSplits();
  bool toggleZoom();
  bool needsCloseConfirmation() const;

 signals:
  void titleChanged(const QString& title);
  void closeRequested(TerminalTab* tab);
  void configChanged(ghostty_config_t config);

 private:
  bool eventFilter(QObject* watched, QEvent* event) override;
  void updateHandles();
  void dragSplit(TerminalWidget* source, QPoint position, bool drop);
  void insertSplit(TerminalWidget* terminal, TerminalWidget* source,
                   ghostty_action_split_direction_e direction);
  void connectTerminal(TerminalWidget* terminal);
  void setActive(TerminalWidget* terminal);
  void collapseSplitter(QSplitter* splitter);
  void equalizeSplitter(QSplitter* splitter);
  void updateZoomVisibility(bool zoomed);

  GhosttyApp* m_app;
  QBoxLayout* m_layout;
  QRubberBand* m_dropPreview;
  TerminalWidget* m_active = nullptr;
  QString m_titleOverride;
  bool m_zoomed = false;
};
