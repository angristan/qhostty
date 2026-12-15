#pragma once

#include <QByteArray>

#include <ghostty.h>

#include <cstdint>

class QKeyEvent;
struct xkb_state;

[[nodiscard]] uint32_t ghosttyUnshiftedCodepoint(
    const QKeyEvent& event, xkb_state* state = nullptr);
[[nodiscard]] QByteArray ghosttyKeyText(const QKeyEvent& event,
                                        uint32_t unshiftedCodepoint);
[[nodiscard]] bool ghosttyShouldSendKeyRelease(const QKeyEvent& event);
[[nodiscard]] ghostty_input_key_e ghosttyLogicalKey(const QKeyEvent& event);
