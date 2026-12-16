#include "input/FocusedSelection.h"
#include "input/ClipboardSnapshot.h"

#include <QByteArray>
#include <QDeadlineTimer>
#include <QDebug>
#include <QScopeGuard>
#include <QThread>

#include <cstring>
#include <utility>
#include <windows.h>

// Simulated copy: the fallback for controls that do not expose their text
// selection through UI Automation (WPS Office's document canvas, self-drawn
// applications, Java without the Access Bridge). The copy chord goes to the
// focused application, the clipboard update is read and the previous
// clipboard content is put back. Runs on the worker thread that also performs
// the native read; nothing here needs the GUI thread.

namespace {
constexpr int kOpenClipboardWaitMs = 500;
constexpr int kPollMs = 10;
} // namespace

struct ClipboardFormat {
    UINT format = 0;
    QByteArray data;        // HGLOBAL formats: text, DIB, HDROP, private formats
    HBITMAP bitmap = nullptr;
    HENHMETAFILE metafile = nullptr;
};

ClipboardSnapshot::ClipboardSnapshot() = default;

ClipboardSnapshot::~ClipboardSnapshot()
{
    discard();
}

void ClipboardSnapshot::discard()
{
    // Handles still held here were not accepted by the clipboard.
    for (auto& format : m_formats) {
        if (format->bitmap) {
            DeleteObject(format->bitmap);
        }
        if (format->metafile) {
            DeleteEnhMetaFile(format->metafile);
        }
    }
    m_formats.clear();
}

bool ClipboardSnapshot::capture()
{
    discard();
    QDeadlineTimer deadline(kOpenClipboardWaitMs);
    while (!OpenClipboard(nullptr)) {
        if (deadline.hasExpired()) {
            return false;
        }
        QThread::msleep(kPollMs);
    }
    const auto close = qScopeGuard([] { CloseClipboard(); });
    UINT id = 0;
    while ((id = EnumClipboardFormats(id)) != 0) {
        // Materializes delayed-rendered formats as well.
        const HANDLE handle = GetClipboardData(id);
        if (!handle) {
            continue; // the owner could not render it: nothing to preserve
        }
        auto format = std::make_unique<ClipboardFormat>();
        format->format = id;
        if (id == CF_BITMAP || id == CF_DSPBITMAP) {
            format->bitmap = static_cast<HBITMAP>(CopyImage(handle, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
        } else if (id == CF_ENHMETAFILE || id == CF_DSPENHMETAFILE) {
            format->metafile = CopyEnhMetaFileW(static_cast<HENHMETAFILE>(handle), nullptr);
        } else if (id == CF_METAFILEPICT || id == CF_DSPMETAFILEPICT || id == CF_PALETTE
                   || id == CF_OWNERDISPLAY) {
            // GDI handles that cannot be cloned faithfully; the DIB and
            // enhanced-metafile companions of such content are preserved.
            continue;
        } else {
            const SIZE_T size = GlobalSize(handle);
            void* bytes = size ? GlobalLock(handle) : nullptr;
            if (!bytes) {
                continue;
            }
            format->data = QByteArray(static_cast<const char*>(bytes), qsizetype(size));
            GlobalUnlock(handle);
        }
        m_formats.push_back(std::move(format));
    }
    return true;
}

bool ClipboardSnapshot::restore()
{
    QDeadlineTimer deadline(kOpenClipboardWaitMs);
    while (!OpenClipboard(nullptr)) {
        if (deadline.hasExpired()) {
            return false;
        }
        QThread::msleep(kPollMs);
    }
    const auto close = qScopeGuard([] { CloseClipboard(); });
    EmptyClipboard(); // also removes the copied text when there was nothing before
    for (auto& format : m_formats) {
        if (format->bitmap) {
            // The clipboard owns the handle from now on.
            if (SetClipboardData(format->format, format->bitmap)) {
                format->bitmap = nullptr;
            }
        } else if (format->metafile) {
            if (SetClipboardData(format->format, format->metafile)) {
                format->metafile = nullptr;
            }
        } else {
            HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, size_t(format->data.size()));
            if (!copy) {
                continue;
            }
            void* bytes = GlobalLock(copy);
            if (bytes) {
                std::memcpy(bytes, format->data.constData(), size_t(format->data.size()));
            }
            GlobalUnlock(copy);
            if (!SetClipboardData(format->format, copy)) {
                GlobalFree(copy);
            }
        }
    }
    m_formats.clear(); // releases the handles the clipboard did not accept
    return true;
}

namespace {

// The chord that triggered the request may still be held: Ctrl+C with a
// lingering Alt or Shift is a different shortcut, and the selection may be
// a drag that is still in progress.
constexpr int kInputReleaseWaitMs = 500;
// Applications publish the copied selection asynchronously; tens of
// milliseconds are typical, the rest bounds a slow application.
constexpr int kClipboardUpdateWaitMs = 400;
constexpr int kClipboardSettlePolls = 3;

QString nothingCopied()
{
    return QStringLiteral("No selected text found");
}

QString passwordControl()
{
    // Same wording as the native read: both refuse for the same reason.
    return QStringLiteral("The focused control does not expose selected text through Windows UI Automation");
}

bool openClipboard()
{
    QDeadlineTimer deadline(kOpenClipboardWaitMs);
    while (!OpenClipboard(nullptr)) {
        if (deadline.hasExpired()) {
            return false;
        }
        QThread::msleep(kPollMs);
    }
    return true;
}

bool focusedControlIsPassword()
{
    const HWND foreground = GetForegroundWindow();
    const DWORD thread = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    if (!thread || !GetGUIThreadInfo(thread, &info) || !info.hwndFocus) {
        return false;
    }
    return (GetWindowLongPtrW(info.hwndFocus, GWL_STYLE) & ES_PASSWORD) != 0;
}

void waitForInputRelease()
{
    constexpr int heldKeys[] = {VK_LMENU, VK_RMENU, VK_LCONTROL, VK_RCONTROL, VK_LSHIFT, VK_RSHIFT,
                                VK_LWIN, VK_RWIN, VK_LBUTTON, VK_RBUTTON};
    QDeadlineTimer deadline(kInputReleaseWaitMs);
    while (!deadline.hasExpired()) {
        bool held = false;
        for (const int key : heldKeys) {
            held = held || (GetAsyncKeyState(key) & 0x8000) != 0;
        }
        if (!held) {
            return;
        }
        QThread::msleep(kPollMs);
    }
}

bool sendCopyChord()
{
    INPUT inputs[4] = {};
    inputs[0].type = inputs[1].type = inputs[2].type = inputs[3].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = inputs[3].ki.wVk = VK_CONTROL;
    inputs[1].ki.wVk = inputs[2].ki.wVk = 'C';
    inputs[2].ki.dwFlags = inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    // Blocked by UIPI for elevated applications; that failure is silent.
    return SendInput(4, inputs, sizeof(INPUT)) == 4;
}

// Waits until the sequence number has moved away from `previous` and then
// stays put for a few polls: writers update it in steps (empty, then one
// entry per format).
bool waitForClipboardUpdate(DWORD previous)
{
    QDeadlineTimer deadline(kClipboardUpdateWaitMs);
    int stable = 0;
    DWORD last = previous;
    while (!deadline.hasExpired()) {
        const DWORD current = GetClipboardSequenceNumber();
        stable = current == last ? stable + 1 : 0;
        last = current;
        if (last != previous && stable >= kClipboardSettlePolls) {
            return true;
        }
        QThread::msleep(kPollMs);
    }
    return false;
}

QString clipboardText()
{
    if (!openClipboard()) {
        return {};
    }
    const auto close = qScopeGuard([] { CloseClipboard(); });
    // Synthesized by the system when only CF_TEXT / CF_OEMTEXT was placed.
    const HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (!handle) {
        return {};
    }
    const SIZE_T bytes = GlobalSize(handle);
    const wchar_t* chars = bytes >= sizeof(wchar_t) ? static_cast<const wchar_t*>(GlobalLock(handle)) : nullptr;
    if (!chars) {
        return {};
    }
    const auto unlock = qScopeGuard([&] { GlobalUnlock(handle); });
    qsizetype length = 0;
    const qsizetype capacity = qsizetype(bytes / sizeof(wchar_t));
    while (length < capacity && chars[length] != L'\0') {
        ++length;
    }
    return QString::fromWCharArray(chars, length);
}

} // namespace

FocusedSelection copyFocusedSelection()
{
    if (focusedControlIsPassword()) {
        return {{}, passwordControl(), false};
    }
    MSG message{};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // key-state access needs a queue
    waitForInputRelease();

    ClipboardSnapshot snapshot;
    if (!snapshot.capture()) {
        return {{}, QStringLiteral("Clipboard is unavailable")};
    }
    const DWORD sequence = GetClipboardSequenceNumber();
    if (!sendCopyChord()) {
        return {{}, QStringLiteral("Failed to simulate copy")};
    }
    if (!waitForClipboardUpdate(sequence)) {
        return {{}, nothingCopied()}; // the application copied nothing: the clipboard is untouched
    }
    const QString text = normalizeSelectionLineEndings(clipboardText());
    if (!snapshot.restore()) {
        qWarning() << "Simulated copy: the clipboard could not be restored";
    }
    if (text.isEmpty()) {
        return {{}, nothingCopied()};
    }
    return {text, {}};
}
