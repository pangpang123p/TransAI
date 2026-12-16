#ifndef FOCUSED_SELECTION_RETRY_H
#define FOCUSED_SELECTION_RETRY_H

#include <QString>
#include <QStringView>

// Chromium (Chrome, Edge, Electron, WebView2) and Gecko (Firefox) build their
// accessibility tree on demand. Until something asks for it, UI Automation
// gets either a placeholder or a document whose selection is not in place:
// Chromium answers for the focused render widget with the legacy window
// object (class "Chrome_RenderWidgetHostHWND", name "Chrome Legacy Window"),
// which has no text pattern and only triggers the tree construction. Either
// way the first probe reads nothing from a "cold" tab.
inline bool isLazyAccessibilityHost(QStringView className, QStringView name)
{
    return className == QLatin1String("Chrome_RenderWidgetHostHWND")
        || className == QLatin1String("MozillaWindowClass")
        || name == QLatin1String("Chrome Legacy Window");
}

// How long the focused element is re-probed while it exposes no text pattern
// or only an empty selection. A control without a text pattern never grows
// one (WPS Office, self-drawn applications), so the default keeps the wait
// short before the simulated copy takes over; a lazy host is replaced by the
// real document as soon as the renderer has serialized it.
constexpr int kDefaultRetryBudgetMs = 500;
constexpr int kLazyHostWarmUpBudgetMs = 2000;
constexpr int kRetryIntervalMs = 100;

#endif // FOCUSED_SELECTION_RETRY_H
