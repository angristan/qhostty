#pragma once

#include <QMainWindow>
#include <QPointer>

#include <ghostty.h>

#include <optional>

class CommandPalette;
class GhosttyApp;
class QCloseEvent;
class QListWidget;
class QStackedWidget;
class QTabBar;
class TerminalTab;
class TerminalWidget;

class MainWindow final : public QMainWindow {
  Q_OBJECT

 public:
  enum class Role {
    Normal,
    QuickTerminal,
  };

  explicit MainWindow(GhosttyApp* app,
                      QWidget* parent = nullptr,
                      const ghostty_surface_config_s* baseConfig = nullptr,
                      bool createInitialTab = true,
                      Role role = Role::Normal);
  ~MainWindow() override;

  int addTab(const ghostty_surface_config_s* baseConfig = nullptr);
  int adoptTab(TerminalTab* tab, const QString& title);
  [[nodiscard]] std::optional<bool> handleAction(
      TerminalWidget* source,
      const ghostty_action_s& action);
  [[nodiscard]] TerminalTab* currentTab() const;
  [[nodiscard]] bool canClose();
  [[nodiscard]] bool isQuickTerminal() const {
    return m_role == Role::QuickTerminal;
  }
  void setQuickTerminalAutohide(bool enabled) {
    m_quickTerminalAutohide = enabled;
  }
  void applyConfig(ghostty_config_t config);
  void closeConfirmed();

 protected:
  void closeEvent(QCloseEvent* event) override;

 private:
  enum class TabBarVisibility {
    Always,
    Auto,
    Never,
  };

  bool ownsFocus() const;
  TerminalTab* tabFor(TerminalWidget* terminal) const;
  void closeTab(int index);
  void closeTabs(const QList<QPointer<TerminalTab>>& tabs);
  void removeTab(TerminalTab* tab);
  void detachTab(int index);
  void connectTab(TerminalTab* tab);
  void setTitleOverride(const QString& title);
  void updateTabTitle(TerminalTab* tab, const QString& title);
  void setFrameless(bool frameless);
  void updateTabBarVisibility();
  void toggleTabOverview();
  void hideTabOverview();
  bool selectTab(int value);
  void toggleCommandPalette(TerminalWidget* source);

  GhosttyApp* m_app;
  QTabBar* m_tabBar;
  QStackedWidget* m_stack;
  QListWidget* m_overview;
  Role m_role;
  QString m_titleOverride;
  bool m_appendTabs = false;
  TabBarVisibility m_tabBarVisibility = TabBarVisibility::Auto;
  QPointer<CommandPalette> m_commandPalette;
  bool m_frameless = false;
  bool m_quickTerminalAutohide = false;
};
