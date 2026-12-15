#include "KeyEventTranslation.h"

#include <QKeyEvent>
#include <QtTest>
#include <QScopeGuard>
#include <xkbcommon/xkbcommon.h>

class KeyEventTranslationTest final : public QObject {
  Q_OBJECT

 private slots:
  void usesActiveLayout_data();
  void usesActiveLayout();
  void normalizesControlLetters();
  void normalizesControlSpace();
  void preservesOrdinaryAndSpecialText();
  void filtersAutoRepeatReleases();
  void mapsLogicalRemappedKeys();
};

void KeyEventTranslationTest::usesActiveLayout_data() {
  QTest::addColumn<int>("group");
  QTest::addColumn<QByteArray>("physical");
  QTest::addColumn<int>("key");
  QTest::addColumn<Qt::KeyboardModifiers>("mods");
  QTest::addColumn<QString>("text");
  QTest::addColumn<uint>("base");
  QTest::newRow("US Shift+2")
      << 0 << QByteArray("AE02") << int(Qt::Key_At)
      << Qt::KeyboardModifiers(Qt::ShiftModifier) << QString("@") << uint('2');
  QTest::newRow("FR Shift+é")
      << 1 << QByteArray("AE02") << int(Qt::Key_2)
      << Qt::KeyboardModifiers(Qt::ShiftModifier) << QString("2") << uint(U'é');
  QTest::newRow("FR é")
      << 1 << QByteArray("AE02") << int(Qt::Key_Eacute)
      << Qt::KeyboardModifiers(Qt::NoModifier) << QString("é") << uint(U'é');
  QTest::newRow("FR AltGr+à")
      << 1 << QByteArray("AE10") << int(Qt::Key_At)
      << Qt::KeyboardModifiers(Qt::GroupSwitchModifier) << QString("@")
      << uint(U'à');
}

void KeyEventTranslationTest::usesActiveLayout() {
  QFETCH(int, group);
  QFETCH(QByteArray, physical);
  QFETCH(int, key);
  QFETCH(Qt::KeyboardModifiers, mods);
  QFETCH(QString, text);
  QFETCH(uint, base);

  auto* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  QVERIFY(context);
  xkb_rule_names names{};
  names.layout = "us,fr";
  auto* map = xkb_keymap_new_from_names(context, &names,
                                        XKB_KEYMAP_COMPILE_NO_FLAGS);
  xkb_context_unref(context);
  QVERIFY(map);
  auto* state = xkb_state_new(map);
  const auto code = xkb_keymap_key_by_name(map, physical.constData());
  xkb_keymap_unref(map);
  QVERIFY(state);
  const auto cleanup = qScopeGuard([&] { xkb_state_unref(state); });
  xkb_state_update_mask(state, 0, 0, 0, 0, 0, group);

  const QKeyEvent press(QEvent::KeyPress, key, mods, code, 0, 0, text);
  const QKeyEvent release(QEvent::KeyRelease, key, mods, code, 0, 0);
  QCOMPARE(ghosttyUnshiftedCodepoint(press, state), base);
  QCOMPARE(ghosttyUnshiftedCodepoint(release, state), base);
  QCOMPARE(ghosttyKeyText(press, base), text.toUtf8());
}

void KeyEventTranslationTest::normalizesControlLetters() {
  const QKeyEvent ctrlD(QEvent::KeyPress, Qt::Key_D, Qt::ControlModifier,
                        QString(QChar(0x04)));
  const uint32_t ctrlDUnshifted = ghosttyUnshiftedCodepoint(ctrlD);
  QCOMPARE(ctrlDUnshifted, static_cast<uint32_t>('d'));
  QCOMPARE(ghosttyKeyText(ctrlD, ctrlDUnshifted), QByteArray("d"));

  const QKeyEvent ctrlShiftD(QEvent::KeyPress, Qt::Key_D,
                             Qt::ControlModifier | Qt::ShiftModifier,
                             QString(QChar(0x04)));
  const uint32_t ctrlShiftDUnshifted = ghosttyUnshiftedCodepoint(ctrlShiftD);
  QCOMPARE(ghosttyKeyText(ctrlShiftD, ctrlShiftDUnshifted), QByteArray("D"));
}

void KeyEventTranslationTest::normalizesControlSpace() {
  const QKeyEvent ctrlSpace(QEvent::KeyPress, Qt::Key_Space,
                            Qt::ControlModifier, QString(QChar(0x00)));
  const uint32_t unshifted = ghosttyUnshiftedCodepoint(ctrlSpace);
  QCOMPARE(unshifted, static_cast<uint32_t>(' '));
  QCOMPARE(ghosttyKeyText(ctrlSpace, unshifted), QByteArray(" "));
}

void KeyEventTranslationTest::filtersAutoRepeatReleases() {
  const QKeyEvent repeatedRelease(QEvent::KeyRelease, Qt::Key_D, Qt::NoModifier,
                                  QStringLiteral("d"), true);
  QVERIFY(!ghosttyShouldSendKeyRelease(repeatedRelease));

  const QKeyEvent realRelease(QEvent::KeyRelease, Qt::Key_D, Qt::NoModifier,
                              QStringLiteral("d"), false);
  QVERIFY(ghosttyShouldSendKeyRelease(realRelease));
}

void KeyEventTranslationTest::mapsLogicalRemappedKeys() {
  const QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCOMPARE(ghosttyLogicalKey(escape), GHOSTTY_KEY_ESCAPE);

  const QKeyEvent capsLock(QEvent::KeyPress, Qt::Key_CapsLock, Qt::NoModifier);
  QCOMPARE(ghosttyLogicalKey(capsLock), GHOSTTY_KEY_CAPS_LOCK);

  const QKeyEvent letter(QEvent::KeyPress, Qt::Key_D, Qt::NoModifier,
                         QStringLiteral("d"));
  QCOMPARE(ghosttyLogicalKey(letter), GHOSTTY_KEY_D);
}

void KeyEventTranslationTest::preservesOrdinaryAndSpecialText() {
  const QKeyEvent shiftedD(QEvent::KeyPress, Qt::Key_D, Qt::ShiftModifier,
                           QStringLiteral("D"));
  QCOMPARE(ghosttyKeyText(shiftedD, ghosttyUnshiftedCodepoint(shiftedD)),
           QByteArray("D"));

  const QKeyEvent ctrlEnter(QEvent::KeyPress, Qt::Key_Return,
                            Qt::ControlModifier, QString(QChar(0x0d)));
  QCOMPARE(ghosttyUnshiftedCodepoint(ctrlEnter), uint32_t(0));
  QCOMPARE(ghosttyKeyText(ctrlEnter, 0), QByteArray(1, '\r'));
}

QTEST_APPLESS_MAIN(KeyEventTranslationTest)

#include "tst_KeyEventTranslation.moc"
