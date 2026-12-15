#pragma once

#include <QAbstractNativeEventFilter>

#include <cstdint>

class QKeyEvent;
struct wl_keyboard;
struct xkb_state;

class KeyboardLayout final : private QAbstractNativeEventFilter {
 public:
  KeyboardLayout();
  ~KeyboardLayout() override;
  KeyboardLayout(const KeyboardLayout&) = delete;
  KeyboardLayout& operator=(const KeyboardLayout&) = delete;

  [[nodiscard]] uint32_t unshiftedCodepoint(const QKeyEvent& event);

 private:
  bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override;
  uint8_t m_xkbEvent = 0;
  bool m_mapChanged = false;
  wl_keyboard* m_keyboard = nullptr;
  xkb_state* m_state = nullptr;
};
