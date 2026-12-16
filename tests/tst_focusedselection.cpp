#include "input/FocusedSelection.h"
#include "input/FocusedSelectionRetry.h"
#include "input/ClipboardSnapshot.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QScopeGuard>
#include <QtConcurrent/QtConcurrentRun>
#include <QtTest>

#include <cstring>
#include <windows.h>

// The real Windows backends against real controls of this process: the UI
// Automation read (including the password refusal and the bounded retry on a
// control without a text pattern) and the simulated copy with its clipboard
// round trip. Each native call runs on a worker thread while this thread
// pumps messages: UI Automation answers a query about our own window by
// sending WM_GETOBJECT to it, so the owner must not be the caller. Cases
// that need the focus skip when another application keeps it (CI).

namespace {

constexpr int kRetrySlackMs = 1500;

struct WinHandle {
    HWND hwnd = nullptr;
    ~WinHandle()
    {
        if (hwnd) {
            DestroyWindow(hwnd);
        }
    }
};

HWND createWindow(const wchar_t* className, DWORD style, const wchar_t* text)
{
    return CreateWindowExW(WS_EX_TOOLWINDOW, className, text, WS_OVERLAPPED | WS_VISIBLE | style,
                           60, 60, 420, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

// Brings `hwnd` to the foreground and focuses it; false when Windows refuses
// (the foreground application keeps the focus) and the caller must skip.
bool takeFocus(HWND hwnd)
{
    const HWND foreground = GetForegroundWindow();
    const DWORD foregroundThread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD self = GetCurrentThreadId();
    if (foregroundThread && foregroundThread != self) {
        AttachThreadInput(self, foregroundThread, TRUE);
    }
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    BringWindowToTop(hwnd);
    SetFocus(hwnd);
    if (foregroundThread && foregroundThread != self) {
        AttachThreadInput(self, foregroundThread, FALSE);
    }
    QCoreApplication::processEvents();
    return GetForegroundWindow() == hwnd && GetFocus() == hwnd;
}

template <typename Fn>
auto pumpUntilDone(Fn&& fn) -> decltype(fn())
{
    QFutureWatcher<decltype(fn())> watcher;
    QEventLoop loop;
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run(std::forward<Fn>(fn)));
    loop.exec();
    return watcher.result();
}

// Clipboard managers grab the clipboard for a moment after every change.
bool openClipboardWithRetry()
{
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (OpenClipboard(nullptr)) {
            return true;
        }
        Sleep(10);
    }
    return false;
}

QString winClipboardText()
{
    if (!openClipboardWithRetry()) {
        return {};
    }
    const auto close = qScopeGuard([] { CloseClipboard(); });
    const HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* chars = handle ? static_cast<const wchar_t*>(GlobalLock(handle)) : nullptr;
    if (!chars) {
        return {};
    }
    const QString text = QString::fromWCharArray(chars);
    GlobalUnlock(handle);
    return text;
}

QByteArray winClipboardData(UINT format)
{
    if (!openClipboardWithRetry()) {
        return {};
    }
    const auto close = qScopeGuard([] { CloseClipboard(); });
    const HANDLE handle = GetClipboardData(format);
    if (!handle) {
        return {};
    }
    const QByteArray data(static_cast<const char*>(GlobalLock(handle)), int(GlobalSize(handle)));
    GlobalUnlock(handle);
    return data;
}

void setClipboardText(const QString& text)
{
    QVERIFY2(openClipboardWithRetry(), "clipboard is held by another process");
    const auto close = qScopeGuard([] { CloseClipboard(); });
    EmptyClipboard();
    const int bytes = (text.size() + 1) * int(sizeof(wchar_t));
    HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, bytes);
    QVERIFY(copy);
    std::memcpy(GlobalLock(copy), text.utf16(), size_t(bytes));
    GlobalUnlock(copy);
    QVERIFY(SetClipboardData(CF_UNICODETEXT, copy));
}

void setClipboardFormats(const QString& text, const QByteArray& privateData, UINT privateFormat)
{
    QVERIFY2(openClipboardWithRetry(), "clipboard is held by another process");
    const auto close = qScopeGuard([] { CloseClipboard(); });
    EmptyClipboard();
    const int bytes = (text.size() + 1) * int(sizeof(wchar_t));
    HGLOBAL textCopy = GlobalAlloc(GMEM_MOVEABLE, bytes);
    QVERIFY(textCopy);
    std::memcpy(GlobalLock(textCopy), text.utf16(), size_t(bytes));
    GlobalUnlock(textCopy);
    QVERIFY(SetClipboardData(CF_UNICODETEXT, textCopy));
    HGLOBAL privateCopy = GlobalAlloc(GMEM_MOVEABLE, privateData.size());
    QVERIFY(privateCopy);
    std::memcpy(GlobalLock(privateCopy), privateData.constData(), size_t(privateData.size()));
    GlobalUnlock(privateCopy);
    QVERIFY(SetClipboardData(privateFormat, privateCopy));
}

} // namespace

class TestFocusedSelection : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void readsSelectedTextOfFocusedControl();
    void emptySelectionIsNotAnError();
    void passwordControlIsRefused();
    void controlWithoutTextPatternRetriesBriefly();
    void simulatedCopyRestoresClipboard();
    void simulatedCopyRefusesPasswordControl();
    void simulatedCopyReportsNothingCopied();
    void snapshotRoundTripsClipboardFormats();

private:
    ClipboardSnapshot m_userClipboard;
};

void TestFocusedSelection::initTestCase()
{
    // The simulated copy exercises the real clipboard; keep the user's
    // content (every format) and put it back when the test is done.
    QVERIFY(m_userClipboard.capture());
}

void TestFocusedSelection::cleanupTestCase()
{
    QVERIFY(m_userClipboard.restore());
}

void TestFocusedSelection::readsSelectedTextOfFocusedControl()
{
    // RichEdit exposes UI Automation's text pattern; the classic EDIT does
    // not (it only has a value pattern) and is covered by the copy tests.
    static const HMODULE richEdit = LoadLibraryW(L"msftedit.dll");
    QVERIFY(richEdit);
    const WinHandle edit{createWindow(L"RICHEDIT50W", 0, L"Hello selection world")};
    QVERIFY(edit.hwnd);
    if (!takeFocus(edit.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    SendMessageW(edit.hwnd, EM_SETSEL, 6, 15);

    const FocusedSelection selection = pumpUntilDone([] { return readFocusedSelection(); });
    QCOMPARE(selection.text, QStringLiteral("selection"));
    QVERIFY2(selection.error.isEmpty(), qPrintable(selection.error));
    QVERIFY(selection.allowSimulatedCopy);
}

void TestFocusedSelection::emptySelectionIsNotAnError()
{
    const WinHandle edit{createWindow(L"RICHEDIT50W", 0, L"caret only")};
    QVERIFY(edit.hwnd);
    if (!takeFocus(edit.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    SendMessageW(edit.hwnd, EM_SETSEL, 2, 2);

    const FocusedSelection selection = pumpUntilDone([] { return readFocusedSelection(); });
    QVERIFY(selection.text.isEmpty());
    QVERIFY2(selection.error.isEmpty(), qPrintable(selection.error));
}

void TestFocusedSelection::passwordControlIsRefused()
{
    const WinHandle edit{createWindow(L"RICHEDIT50W", ES_PASSWORD, L"secret words")};
    QVERIFY(edit.hwnd);
    if (!takeFocus(edit.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    SendMessageW(edit.hwnd, EM_SETSEL, 0, -1);

    const FocusedSelection selection = pumpUntilDone([] { return readFocusedSelection(); });
    QVERIFY(selection.text.isEmpty());
    QVERIFY(!selection.error.isEmpty());
    QVERIFY(!selection.allowSimulatedCopy);
}

void TestFocusedSelection::controlWithoutTextPatternRetriesBriefly()
{
    const WinHandle button{createWindow(L"BUTTON", 0, L"no text here")};
    QVERIFY(button.hwnd);
    if (!takeFocus(button.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }

    QElapsedTimer timer;
    timer.start();
    const FocusedSelection selection = pumpUntilDone([] { return readFocusedSelection(); });
    QVERIFY(timer.elapsed() >= kDefaultRetryBudgetMs);
    QVERIFY(timer.elapsed() < kDefaultRetryBudgetMs + kRetrySlackMs);
    QVERIFY(selection.text.isEmpty());
    QVERIFY(!selection.error.isEmpty());
    QVERIFY(selection.allowSimulatedCopy);
}

void TestFocusedSelection::simulatedCopyRestoresClipboard()
{
    const UINT privateFormat = RegisterClipboardFormatW(L"TransAI/Test/Private");
    const QByteArray privateData("\xff\0TransAI", 9);
    const QString before = QStringLiteral("clipboard content before the copy");
    const WinHandle edit{createWindow(L"EDIT", 0, L"Copy this selection")};
    QVERIFY(edit.hwnd);
    if (!takeFocus(edit.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    SendMessageW(edit.hwnd, EM_SETSEL, 5, 19);
    setClipboardFormats(before, privateData, privateFormat);

    const FocusedSelection selection = pumpUntilDone([] { return copyFocusedSelection(); });
    QCOMPARE(selection.text, QStringLiteral("this selection"));
    QVERIFY2(selection.error.isEmpty(), qPrintable(selection.error));
    QCOMPARE(winClipboardText(), before);
    QCOMPARE(winClipboardData(privateFormat), privateData);
}

void TestFocusedSelection::simulatedCopyRefusesPasswordControl()
{
    const QString before = QStringLiteral("clipboard content before the copy");
    const WinHandle edit{createWindow(L"EDIT", ES_PASSWORD, L"secret words")};
    QVERIFY(edit.hwnd);
    if (!takeFocus(edit.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    SendMessageW(edit.hwnd, EM_SETSEL, 0, -1);
    setClipboardText(before);

    const FocusedSelection selection = pumpUntilDone([] { return copyFocusedSelection(); });
    QVERIFY(selection.text.isEmpty());
    QVERIFY(!selection.error.isEmpty());
    QVERIFY(!selection.allowSimulatedCopy);
    QCOMPARE(winClipboardText(), before);
}

void TestFocusedSelection::simulatedCopyReportsNothingCopied()
{
    // A focused button has no copy command: the clipboard must stay untouched
    // and the failure must be the ordinary "nothing selected" report.
    const QString before = QStringLiteral("clipboard content before the copy");
    const WinHandle button{createWindow(L"BUTTON", 0, L"ignores Ctrl+C")};
    QVERIFY(button.hwnd);
    if (!takeFocus(button.hwnd)) {
        QSKIP("Another application keeps the foreground focus");
    }
    setClipboardText(before);

    const FocusedSelection selection = pumpUntilDone([] { return copyFocusedSelection(); });
    QVERIFY(selection.text.isEmpty());
    QCOMPARE(selection.error, QStringLiteral("No selected text found"));
    QCOMPARE(winClipboardText(), before);
}

void TestFocusedSelection::snapshotRoundTripsClipboardFormats()
{
    const UINT privateFormat = RegisterClipboardFormatW(L"TransAI/Test/Private");
    const QByteArray privateData("\xff\0TransAI", 9);
    const QString before = QStringLiteral("text kept across the snapshot");
    setClipboardFormats(before, privateData, privateFormat);

    ClipboardSnapshot snapshot;
    QVERIFY(snapshot.capture());
    setClipboardText(QStringLiteral("replaced meanwhile"));
    QCOMPARE(winClipboardText(), QStringLiteral("replaced meanwhile"));
    QVERIFY(snapshot.restore());

    QCOMPARE(winClipboardText(), before);
    QCOMPARE(winClipboardData(privateFormat), privateData);
}

QTEST_GUILESS_MAIN(TestFocusedSelection)
#include "tst_focusedselection.moc"
