#ifndef SELECTION_CAPTURE_POLICY_H
#define SELECTION_CAPTURE_POLICY_H

#include <QString>
#include <QStringView>

#include "input/FocusedSelection.h"

// How selection translation obtains the selected text on platforms with a
// native read (Windows UI Automation, macOS Accessibility). Linux always
// reads the X11 primary selection and ignores this.
enum class SelectionCaptureMode {
    // Native read first. A control that exposes no text selection (WPS
    // Office, self-drawn applications, Java without the Access Bridge) is
    // then read through a simulated copy.
    Auto,
    // Read-only: never send keys, never touch the clipboard.
    AccessibilityOnly,
    // Always simulate the copy chord, for applications whose text pattern is
    // missing, slow or wrong.
    CopyOnly,
};

// Stored / QML values: "auto" | "accessibility" | "copy". Anything else
// (including an empty value) resolves to Auto, so an older config without
// the key keeps working.
inline SelectionCaptureMode parseSelectionCaptureMode(QStringView value)
{
    const QString normalized = value.trimmed().toString().toLower();
    if (normalized == QLatin1String("accessibility")) {
        return SelectionCaptureMode::AccessibilityOnly;
    }
    if (normalized == QLatin1String("copy")) {
        return SelectionCaptureMode::CopyOnly;
    }
    return SelectionCaptureMode::Auto;
}

inline QString selectionCaptureModeValue(SelectionCaptureMode mode)
{
    switch (mode) {
    case SelectionCaptureMode::AccessibilityOnly:
        return QStringLiteral("accessibility");
    case SelectionCaptureMode::CopyOnly:
        return QStringLiteral("copy");
    case SelectionCaptureMode::Auto:
        break;
    }
    return QStringLiteral("auto");
}

// Whether the native read can be skipped altogether.
inline bool skipsNativeRead(SelectionCaptureMode mode)
{
    return mode == SelectionCaptureMode::CopyOnly;
}

// Whether a finished native read should be followed by a simulated copy.
// Only a control that exposes no text selection may fall back: an empty
// selection from a working control is authoritative, and a password control
// stays unread on purpose.
inline bool shouldSimulateCopy(SelectionCaptureMode mode, const FocusedSelection& native)
{
    if (mode == SelectionCaptureMode::AccessibilityOnly) {
        return false;
    }
    return !native.error.isEmpty() && native.allowSimulatedCopy;
}

#endif // SELECTION_CAPTURE_POLICY_H
