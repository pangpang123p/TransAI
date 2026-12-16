#ifndef CLIPBOARD_SNAPSHOT_H
#define CLIPBOARD_SNAPSHOT_H

#include <windows.h>

#include <memory>
#include <vector>

struct ClipboardFormat;

// Every format of the Windows clipboard, cloned while the clipboard is open
// and put back afterwards. Text, DIB, file-list and private formats are
// copied as bytes; bitmaps and enhanced metafiles are cloned as GDI handles.
class ClipboardSnapshot
{
public:
    ClipboardSnapshot();
    ~ClipboardSnapshot();
    ClipboardSnapshot(const ClipboardSnapshot&) = delete;
    ClipboardSnapshot& operator=(const ClipboardSnapshot&) = delete;

    // False when another process keeps the clipboard open; nothing is held.
    bool capture();
    // Replaces the clipboard content with the captured one (an empty
    // snapshot clears it). False when the clipboard could not be reopened.
    bool restore();

private:
    void discard();
    std::vector<std::unique_ptr<ClipboardFormat>> m_formats;
};

#endif // CLIPBOARD_SNAPSHOT_H
