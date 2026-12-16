#include "input/FocusedSelection.h"
#include "input/FocusedSelectionRetry.h"
#include "input/SelectionCapturePolicy.h"

#include <QtTest>

// Pure policy behind the selection hotkey on Windows: which capture mode a
// stored value means, when a failed native read may fall back to a simulated
// copy, how the Chromium accessibility stub is recognised, and the
// line-ending normalization shared by both native reads.
class TestSelectionCapturePolicy : public QObject
{
    Q_OBJECT

private slots:
    void parsesStoredValues_data()
    {
        QTest::addColumn<QString>("stored");
        QTest::addColumn<int>("expected");
        QTest::newRow("auto") << QStringLiteral("auto") << int(SelectionCaptureMode::Auto);
        QTest::newRow("accessibility") << QStringLiteral("accessibility") << int(SelectionCaptureMode::AccessibilityOnly);
        QTest::newRow("copy") << QStringLiteral("copy") << int(SelectionCaptureMode::CopyOnly);
        QTest::newRow("case and blanks") << QStringLiteral("  Copy ") << int(SelectionCaptureMode::CopyOnly);
        QTest::newRow("empty (older config)") << QString() << int(SelectionCaptureMode::Auto);
        QTest::newRow("unknown") << QStringLiteral("uia") << int(SelectionCaptureMode::Auto);
    }

    void parsesStoredValues()
    {
        QFETCH(QString, stored);
        QFETCH(int, expected);
        QCOMPARE(int(parseSelectionCaptureMode(stored)), expected);
    }

    void valuesRoundTrip()
    {
        for (const auto mode : {SelectionCaptureMode::Auto, SelectionCaptureMode::AccessibilityOnly,
                                SelectionCaptureMode::CopyOnly}) {
            QCOMPARE(parseSelectionCaptureMode(selectionCaptureModeValue(mode)), mode);
        }
        QCOMPARE(selectionCaptureModeValue(SelectionCaptureMode::Auto), QStringLiteral("auto"));
        QCOMPARE(selectionCaptureModeValue(SelectionCaptureMode::AccessibilityOnly), QStringLiteral("accessibility"));
        QCOMPARE(selectionCaptureModeValue(SelectionCaptureMode::CopyOnly), QStringLiteral("copy"));
    }

    void onlyCopyModeSkipsTheNativeRead()
    {
        QVERIFY(skipsNativeRead(SelectionCaptureMode::CopyOnly));
        QVERIFY(!skipsNativeRead(SelectionCaptureMode::Auto));
        QVERIFY(!skipsNativeRead(SelectionCaptureMode::AccessibilityOnly));
    }

    void simulatedCopyFollowsOnlyUnreadControls_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("error");
        QTest::addColumn<bool>("allowSimulatedCopy");
        QTest::addColumn<bool>("expected");

        const int autoMode = int(SelectionCaptureMode::Auto);
        const int accessibilityOnly = int(SelectionCaptureMode::AccessibilityOnly);
        QTest::newRow("auto: read succeeded") << autoMode << QStringLiteral("selected text") << QString() << true << false;
        QTest::newRow("auto: control reports no selection") << autoMode << QString() << QString() << true << false;
        QTest::newRow("auto: control exposes no text pattern")
            << autoMode << QString() << QStringLiteral("no text pattern") << true << true;
        QTest::newRow("auto: password control stays unread")
            << autoMode << QString() << QStringLiteral("no text pattern") << false << false;
        QTest::newRow("accessibility only: never copies")
            << accessibilityOnly << QString() << QStringLiteral("no text pattern") << true << false;
    }

    void simulatedCopyFollowsOnlyUnreadControls()
    {
        QFETCH(int, mode);
        QFETCH(QString, text);
        QFETCH(QString, error);
        QFETCH(bool, allowSimulatedCopy);
        QFETCH(bool, expected);
        const FocusedSelection native{text, error, allowSimulatedCopy};
        QCOMPARE(shouldSimulateCopy(SelectionCaptureMode(mode), native), expected);
    }

    void recognisesLazyAccessibilityHosts_data()
    {
        QTest::addColumn<QString>("className");
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("expected");
        QTest::newRow("legacy window object (class)") << QStringLiteral("Chrome_RenderWidgetHostHWND")
                                                     << QStringLiteral("anything") << true;
        QTest::newRow("legacy window object (name)") << QStringLiteral("Chrome_RenderWidgetHostHWND")
                                                     << QStringLiteral("Chrome Legacy Window") << true;
        QTest::newRow("warm document") << QStringLiteral("") << QStringLiteral("Some page title") << false;
        QTest::newRow("Qt group (WPS canvas)") << QStringLiteral("KxWpsView") << QString() << false;
        QTest::newRow("Firefox top-level window") << QStringLiteral("MozillaWindowClass") << QStringLiteral("page") << true;
        QTest::newRow("Mozilla in a name is not enough") << QString() << QStringLiteral("Mozilla docs") << false;
    }

    void recognisesLazyAccessibilityHosts()
    {
        QFETCH(QString, className);
        QFETCH(QString, name);
        QFETCH(bool, expected);
        QCOMPARE(isLazyAccessibilityHost(className, name), expected);
    }

    void lazyHostWarmUpOutlastsThePlainRetry()
    {
        // A control without a text pattern never grows one, so the wait must
        // be short; the Chromium stub is replaced by the real document, which
        // may take a moment on a heavy page.
        QVERIFY(kLazyHostWarmUpBudgetMs > kDefaultRetryBudgetMs);
        QVERIFY(kRetryIntervalMs > 0);
        QVERIFY(kDefaultRetryBudgetMs >= kRetryIntervalMs);
    }

    void normalizesLineEndings_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::newRow("RichEdit CR") << QStringLiteral("one\rtwo") << QStringLiteral("one\ntwo");
        QTest::newRow("clipboard CRLF") << QStringLiteral("one\r\ntwo") << QStringLiteral("one\ntwo");
        QTest::newRow("Chromium LF untouched") << QStringLiteral("one\ntwo") << QStringLiteral("one\ntwo");
        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("mixed") << QStringLiteral("a\r\nb\rc\nd") << QStringLiteral("a\nb\nc\nd");
    }

    void normalizesLineEndings()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(normalizeSelectionLineEndings(input), expected);
    }
};

QTEST_GUILESS_MAIN(TestSelectionCapturePolicy)
#include "tst_selectioncapturepolicy.moc"
