#include "input/FocusedSelection.h"
#include "input/SelectionTextProvider.h"

#include <QCoreApplication>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThreadPool>
#include <QtTest>

#include <atomic>

namespace {
struct Script {
    QSemaphore entered;
    QSemaphore resume;
    std::atomic_int reads{0};
    std::atomic_int copies{0};
    FocusedSelection next;
    FocusedSelection copyResult{{}, QStringLiteral("No selected text found")};
};
Script* script = nullptr;

const QString copyError = QStringLiteral("No selected text found");
const QString uiError = QStringLiteral("The focused control does not expose selected text through Windows UI Automation");
} // namespace

// Link-time substitutes for UIA/AX and the simulated copy. Only the first
// lookup blocks, so a broken implementation submitting extra work can't
// deadlock the test on teardown.
FocusedSelection readFocusedSelection()
{
    if (++script->reads == 1) {
        script->entered.release();
        script->resume.acquire();
        return {QStringLiteral("obsolete selection"), {}};
    }
    return script->next;
}

FocusedSelection copyFocusedSelection()
{
    ++script->copies;
    return script->copyResult;
}

Q_DECLARE_METATYPE(FocusedSelection)

class NativeSelectionQueueTest : public QObject {
    Q_OBJECT
private slots:
    void overlappingRequests_data()
    {
        QTest::addColumn<QString>("captureMode");
        QTest::addColumn<bool>("cancel");
        QTest::addColumn<bool>("requestAfterCancel");
        QTest::addColumn<bool>("awaitTimeout");
        QTest::addColumn<FocusedSelection>("native");
        QTest::addColumn<QString>("copyText");
        QTest::addColumn<QString>("expectedFailure");
        QTest::addColumn<int>("expectedCopies");
        const QString fresh = QStringLiteral("  fresh selection\n");
        QTest::newRow("latest wins") << "auto" << false << false << false << FocusedSelection{fresh, {}}
                                     << QString() << QString() << 0;
        QTest::newRow("cancel discards pending") << "auto" << true << false << false << FocusedSelection{fresh, {}}
                                                 << QString() << QString() << 0;
        QTest::newRow("explicit request after cancel") << "auto" << true << true << false
                                                       << FocusedSelection{fresh, {}} << QString() << QString() << 0;
        QTest::newRow("blank selection") << "auto" << false << false << false
                                         << FocusedSelection{QStringLiteral(" \n"), {}} << QString()
                                         << QStringLiteral("No selected text found") << 0;
        QTest::newRow("no text pattern: simulated copy takes over")
            << "auto" << false << false << false << FocusedSelection{{}, uiError}
            << QStringLiteral("copied selection") << QString() << 1;
        QTest::newRow("no text pattern and nothing copied")
            << "auto" << false << false << false << FocusedSelection{{}, uiError} << QString() << copyError << 1;
        QTest::newRow("no text pattern: accessibility-only never copies")
            << "accessibility" << false << false << false << FocusedSelection{{}, uiError} << QString() << uiError << 0;
        QTest::newRow("password control stays unread")
            << "auto" << false << false << false << FocusedSelection{{}, uiError, false}
            << QStringLiteral("must not be reached") << uiError << 0;
        QTest::newRow("timeout discards pending; next request recovers")
            << "auto" << false << false << true << FocusedSelection{fresh, {}} << QString()
            << QStringLiteral("The focused application did not respond. Try screenshot translation instead.") << 0;
    }

    void overlappingRequests()
    {
        QFETCH(QString, captureMode);
        QFETCH(bool, cancel);
        QFETCH(bool, requestAfterCancel);
        QFETCH(bool, awaitTimeout);
        QFETCH(FocusedSelection, native);
        QFETCH(QString, copyText);
        QFETCH(QString, expectedFailure);
        QFETCH(int, expectedCopies);
        Script fixture;
        script = &fixture;
        auto* pool = QThreadPool::globalInstance();
        const auto cleanup = qScopeGuard([&] {
            fixture.resume.release(); // also unblock on early assertion failure
            pool->waitForDone();
            script = nullptr;
        });
        SelectionTextProvider provider;
        provider.captureMode(captureMode);
        QSignalSpy ready(&provider, &SelectionTextProvider::selectedTextReady);
        QSignalSpy failed(&provider, &SelectionTextProvider::selectedTextFailed);

        provider.requestSelectedText();
        QVERIFY(fixture.entered.tryAcquire(1, 5000));
        for (int i = 0; i < 4; ++i)
            provider.requestSelectedText();
        if (cancel)
            provider.cancelRequest();
        if (requestAfterCancel)
            provider.requestSelectedText();
        if (awaitTimeout) {
            QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 6000);
            QCOMPARE(failed.first().first().toString(), expectedFailure);
        }

        // Drain already-submitted work without dispatching the watcher's
        // finished event. Even on a single-thread pool, extra jobs show up here.
        fixture.resume.release();
        QVERIFY(pool->waitForDone(5000));
        QCOMPARE(fixture.reads.load(), 1);
        fixture.next = native; // selection available only to a fresh read
        fixture.copyResult = {copyText, copyText.isEmpty() ? copyError : QString()};
        QCoreApplication::sendPostedEvents();
        QVERIFY(pool->waitForDone(5000));
        QCoreApplication::sendPostedEvents();

        if (awaitTimeout) {
            QCOMPARE(fixture.reads.load(), 1);
            QCOMPARE(ready.count(), 0);
            QCOMPARE(failed.count(), 1);
            provider.requestSelectedText();
            QTRY_COMPARE(ready.count(), 1);
            QCOMPARE(ready.first().first().toString(), native.text);
        } else if (cancel && !requestAfterCancel) {
            QCOMPARE(fixture.reads.load(), 1);
            QCOMPARE(ready.count() + failed.count(), 0);
        } else {
            QCOMPARE(fixture.reads.load(), 2);
            if (expectedFailure.isEmpty()) {
                QCOMPARE(failed.count(), 0);
                QCOMPARE(ready.count(), 1);
                QCOMPARE(ready.first().first().toString(),
                         copyText.isEmpty() ? native.text : copyText);
            } else {
                QCOMPARE(ready.count(), 0);
                QCOMPARE(failed.count(), 1);
                QCOMPARE(failed.first().first().toString(), expectedFailure);
            }
        }
        QCOMPARE(fixture.copies.load(), expectedCopies);
    }

    void copyModeSkipsTheNativeRead()
    {
        Script fixture;
        script = &fixture;
        auto* pool = QThreadPool::globalInstance();
        const auto cleanup = qScopeGuard([&] {
            pool->waitForDone();
            script = nullptr;
        });
        SelectionTextProvider provider;
        provider.captureMode(QStringLiteral("copy"));
        QSignalSpy ready(&provider, &SelectionTextProvider::selectedTextReady);
        QSignalSpy failed(&provider, &SelectionTextProvider::selectedTextFailed);

        fixture.copyResult = {QStringLiteral("copied selection"), {}};
        provider.requestSelectedText();
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().first().toString(), QStringLiteral("copied selection"));
        QCOMPARE(fixture.reads.load(), 0);
        QCOMPARE(fixture.copies.load(), 1);
        QCOMPARE(failed.count(), 0);
    }
};

QTEST_GUILESS_MAIN(NativeSelectionQueueTest)
#include "tst_nativeselectionqueue.moc"
