#ifndef FOCUSED_SELECTION_H
#define FOCUSED_SELECTION_H

#include <QString>

// Selected text of the focused control in the foreground application.
//
// text is empty without an error when the control simply has no nonempty
// selection (e.g. only a caret). error carries a fixed English sentence (it
// doubles as an I18n key) when the platform could not read the control.
struct FocusedSelection {
    QString text;
    QString error;
    // False when the platform refused on purpose (a password control): a
    // simulated copy must not bypass that refusal.
    bool allowSimulatedCopy = true;
};

// Read-only native query (Windows UI Automation / macOS Accessibility).
FocusedSelection readFocusedSelection();

// Sends the platform's copy chord to the focused application, reads the
// clipboard update and puts the previous clipboard content back. Used for
// controls that expose no text selection and by users who prefer it.
FocusedSelection copyFocusedSelection();

// Providers disagree on line endings (RichEdit "\r", Chromium "\n", the
// clipboard "\r\n"); the app works with plain "\n".
inline QString normalizeSelectionLineEndings(QString text)
{
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(u'\r', u'\n');
    return text;
}

#endif // FOCUSED_SELECTION_H
