#pragma once

#include "KeyboardLayout.h"

#include <QList>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <atomic>

#include <ghostty.h>

class GlobalShortcuts;
class MainWindow;
class QPlainTextEdit;
class QTimer;
class TerminalWidget;

class GhosttyApp final : public QObject {
  Q_OBJECT

 public:
  explicit GhosttyApp(QObject* parent = nullptr);
  ~GhosttyApp() override;

  bool initialize();
  bool reloadConfig(bool soft = false);
  bool reloadConfig(TerminalWidget* widget, bool soft = false);

  [[nodiscard]] ghostty_app_t handle() const { return m_app; }
  [[nodiscard]] KeyboardLayout& keyboardLayout() {
    return m_keyboardLayout;
  }
  [[nodiscard]] ghostty_config_t config() const { return m_config; }

  MainWindow* createWindow(
      const ghostty_surface_config_s* baseConfig = nullptr);
  MainWindow* activate(const QStringList& arguments,
                       const QString& workingDirectory);
  void toggleQuickTerminal();
  bool performBindingAction(const QString& action);
  void sendNotification(const QString& title, const QString& body,
                        TerminalWidget* source);
  void registerWindow(MainWindow* window);
  void unregisterWindow(MainWindow* window);
  void registerSurface(TerminalWidget* widget);
  void unregisterSurface(TerminalWidget* widget);

 private slots:
  void notificationActivated(uint id, const QString& action);
  void notificationClosed(uint id, uint reason);

 private:
  static void wakeupCallback(void* userdata);
  static bool actionCallback(ghostty_app_t app,
                             ghostty_target_s target,
                             ghostty_action_s action);
  static ghostty_clipboard_read_result_e readClipboardCallback(
      void* userdata, ghostty_clipboard_e location, void* state,
      const char* const* mimes, size_t count, bool list);
  static void confirmReadClipboardCallback(void* userdata,
                                           const ghostty_clipboard_confirm_s* contents,
                                           void* state,
                                           ghostty_clipboard_request_e request);
  static void writeClipboardCallback(
      void* userdata,
      ghostty_clipboard_e location,
      const ghostty_clipboard_content_s* contents,
      size_t count,
      bool confirm);
  static void closeSurfaceCallback(void* userdata, bool processAlive);

  bool handleAction(ghostty_target_s target, ghostty_action_s action);
  void scheduleTick();
  void scheduleQuitTimer();
  void tick();
  void syncColorScheme();
  void showDiagnostics(ghostty_config_t config);

  static TerminalWidget* widgetForTarget(ghostty_target_s target);

  KeyboardLayout m_keyboardLayout;
  ghostty_config_t m_config = nullptr;
  ghostty_app_t m_app = nullptr;
  GlobalShortcuts* m_globalShortcuts = nullptr;
  QTimer* m_quitTimer = nullptr;
  uint64_t m_quitDelayRemainingNs = 0;
  uint64_t m_quitTimerChunkNs = 0;
  QList<MainWindow*> m_windows;
  QPointer<MainWindow> m_quickTerminal;
  QPointer<QPlainTextEdit> m_diagnostics;
  QSet<TerminalWidget*> m_surfaces;
  QHash<uint, QPointer<TerminalWidget>> m_notifications;
  std::atomic_bool m_tickQueued = false;
};
