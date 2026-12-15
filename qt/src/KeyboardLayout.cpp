#include "KeyboardLayout.h"

#include "KeyEventTranslation.h"

#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#if QT_CONFIG(xcb)
#include <X11/extensions/XKB.h>
#include <xcb/xcb.h>
#include <xkbcommon/xkbcommon-x11.h>
#endif

namespace {
xkb_state* readKeymap(uint32_t format, int fd, uint32_t size) {
  QFile file;
  if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    close(fd);
    return nullptr;
  }
  if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
    return nullptr;
  }

  const QByteArray data = file.read(size);
  if (data.size() != size) {
    return nullptr;
  }
  auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  if (!context) {
    return nullptr;
  }
  auto* map = xkb_keymap_new_from_string(context, data.constData(),
                                         XKB_KEYMAP_FORMAT_TEXT_V1,
                                         XKB_KEYMAP_COMPILE_NO_FLAGS);
  xkb_context_unref(context);
  if (!map) {
    return nullptr;
  }
  auto* state = xkb_state_new(map);
  xkb_keymap_unref(map);
  return state;
}
}  // namespace

KeyboardLayout::KeyboardLayout() {
#if QT_CONFIG(xcb)
  if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
    if (xkb_x11_setup_xkb_extension(
            x11->connection(), XKB_X11_MIN_MAJOR_XKB_VERSION,
            XKB_X11_MIN_MINOR_XKB_VERSION, XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS,
            nullptr, nullptr, &m_xkbEvent, nullptr)) {
      m_mapChanged = true;
      qGuiApp->installNativeEventFilter(this);
    }
    return;
  }
#endif
  auto* wayland =
      qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
  if (!wayland || !wayland->seat() || !wayland->keyboard()) {
    return;
  }

  // Qt owns its keyboard listener. Subscribe separately for keymap and group
  // changes only; Qt still handles all actual key events, repeat and compose.
  static const wl_keyboard_listener listener{
      .keymap = [](void* data, wl_keyboard*, uint32_t format, int fd, uint32_t size) {
        auto* layout = static_cast<KeyboardLayout*>(data);
        xkb_state_unref(layout->m_state);
        layout->m_state = readKeymap(format, fd, size);
      },
      .enter = [](void*, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {},
      .leave = [](void*, wl_keyboard*, uint32_t, wl_surface*) {},
      .key = [](void*, wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t) {},
      .modifiers = [](void* data, wl_keyboard*, uint32_t, uint32_t, uint32_t,
                      uint32_t, uint32_t group) {
        if (auto* state = static_cast<KeyboardLayout*>(data)->m_state) {
          xkb_state_update_mask(state, 0, 0, 0, 0, 0, group);
        }
      },
      .repeat_info = [](void*, wl_keyboard*, int32_t, int32_t) {},
  };
  m_keyboard = wl_seat_get_keyboard(wayland->seat());
  if (m_keyboard) {
    wl_keyboard_add_listener(m_keyboard, &listener, this);
  }
}

KeyboardLayout::~KeyboardLayout() {
  if (m_keyboard) {
    if (wl_keyboard_get_version(m_keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
      wl_keyboard_release(m_keyboard);
    } else {
      wl_keyboard_destroy(m_keyboard);
    }
  }
  xkb_state_unref(m_state);
}

bool KeyboardLayout::nativeEventFilter(const QByteArray& type, void* message,
                                       qintptr*) {
#if QT_CONFIG(xcb)
  // Qt already subscribes to XKB notifications. Coalesce map replacements
  // until the next key, without consuming any of Qt's events.
  if (type == "xcb_generic_event_t") {
    const auto* event = static_cast<xcb_generic_event_t*>(message);
    if ((event->response_type & 0x7f) == m_xkbEvent &&
        (event->pad0 == XkbMapNotify || event->pad0 == XkbNewKeyboardNotify)) {
      m_mapChanged = true;
    }
  }
#endif
  return false;
}

uint32_t KeyboardLayout::unshiftedCodepoint(const QKeyEvent& event) {
#if QT_CONFIG(xcb)
  if (m_mapChanged) {
    m_mapChanged = false;
    auto* connection = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()
                           ->connection();
    const auto device = xkb_x11_get_core_keyboard_device_id(connection);
    xkb_state_unref(m_state);
    m_state = nullptr;
    if (auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {
      if (auto* map = xkb_x11_keymap_new_from_device(
              context, connection, device, XKB_KEYMAP_COMPILE_NO_FLAGS)) {
        m_state = xkb_state_new(map);
        xkb_keymap_unref(map);
      }
      xkb_context_unref(context);
    }
  }
  if (m_xkbEvent && m_state) {
    const auto group = XkbGroupForCoreState(event.nativeModifiers());
    xkb_state_update_mask(m_state, 0, 0, 0, 0, 0, group);
  }
#endif
  return ghosttyUnshiftedCodepoint(event, m_state);
}
