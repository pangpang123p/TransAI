#include "input/FocusedSelection.h"
#include "input/FocusedSelectionRetry.h"

#include <QElapsedTimer>
#include <QScopeGuard>
#include <QStringView>
#include <QThread>
#include <utility>
#include <windows.h>
#include <uiautomation.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {

// Some applications report focus on a leaf (a generic focusable group, a
// static text node) while the owning document exposes the selection.
constexpr int kTextPatternAncestorDepth = 4;

FocusedSelection unavailable(bool allowSimulatedCopy = true)
{
    return {{},
            QStringLiteral("The focused control does not expose selected text through Windows UI Automation"),
            allowSimulatedCopy};
}

bool isPassword(IUIAutomationElement* element)
{
    BOOL password = FALSE;
    return SUCCEEDED(element->get_CurrentIsPassword(&password)) && password;
}

bool isUsable(const ComPtr<IUIAutomationTextPattern>& pattern)
{
    // Window elements answer S_OK with a null pattern; that is not support.
    return pattern.Get() != nullptr;
}

ComPtr<IUIAutomationTextPattern> textPattern(IUIAutomation* automation, IUIAutomationElement* element)
{
    ComPtr<IUIAutomationTreeWalker> walker;
    if (FAILED(automation->get_ControlViewWalker(walker.GetAddressOf())) || !walker) {
        return {};
    }
    ComPtr<IUIAutomationElement> current = element;
    for (int depth = 0; current; ++depth) {
        ComPtr<IUIAutomationTextPattern> pattern;
        if (SUCCEEDED(current->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(pattern.GetAddressOf())))
            && isUsable(pattern)) {
            return pattern;
        }
        if (depth >= kTextPatternAncestorDepth) {
            break;
        }
        ComPtr<IUIAutomationElement> parent;
        if (FAILED(walker->GetParentElement(current.Get(), parent.GetAddressOf()))) {
            break;
        }
        current = parent;
    }
    return {};
}

QString selectionText(IUIAutomationTextPattern* pattern)
{
    ComPtr<IUIAutomationTextRangeArray> ranges;
    if (FAILED(pattern->GetSelection(ranges.GetAddressOf())) || !ranges) {
        return {};
    }
    int count = 0;
    if (FAILED(ranges->get_Length(&count))) {
        return {};
    }
    QString selected;
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationTextRange> range;
        if (FAILED(ranges->GetElement(i, range.GetAddressOf())) || !range) {
            return {};
        }
        BSTR text = nullptr;
        const auto freeText = qScopeGuard([&] { SysFreeString(text); });
        if (FAILED(range->GetText(-1, &text))) {
            return {};
        }
        const UINT length = SysStringLen(text);
        if (length != 0) {
            if (!selected.isEmpty()) {
                selected += u'\n';
            }
            selected += QStringView(text, length);
        }
    }
    return normalizeSelectionLineEndings(std::move(selected));
}

bool isLazyHost(IUIAutomationElement* element)
{
    BSTR className = nullptr;
    BSTR name = nullptr;
    const auto free = qScopeGuard([&] {
        SysFreeString(className);
        SysFreeString(name);
    });
    if (FAILED(element->get_CurrentClassName(&className)) || FAILED(element->get_CurrentName(&name))) {
        return false;
    }
    return isLazyAccessibilityHost(QStringView(className, SysStringLen(className)),
                                   QStringView(name, SysStringLen(name)));
}

} // namespace

FocusedSelection readFocusedSelection()
{
    // Called on a non-UI thread, in its own COM apartment. Release interfaces
    // before balancing CoInitializeEx, including when it returns S_FALSE.
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return unavailable();
    }
    const auto uninitialize = qScopeGuard([] { CoUninitialize(); });
    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(automation.GetAddressOf())))) {
        return unavailable();
    }

    // One probe is not enough. Chromium-based applications answer the first
    // query on a cold tab with a stub that has no text pattern and only
    // starts building the real tree; Firefox reports a text pattern before
    // its selection is in place. Re-probe within a budget that depends on
    // what the focused element looks like.
    QElapsedTimer timer;
    timer.start();
    FocusedSelection result = unavailable();
    while (true) {
        ComPtr<IUIAutomationElement> focus;
        if (FAILED(automation->GetFocusedElement(focus.GetAddressOf())) || !focus) {
            return unavailable();
        }
        if (isPassword(focus.Get())) {
            return unavailable(false);
        }
        const ComPtr<IUIAutomationTextPattern> pattern = textPattern(automation.Get(), focus.Get());
        if (pattern) {
            result = {selectionText(pattern.Get()), {}, true};
            if (!result.text.isEmpty()) {
                return result;
            }
        } else {
            result = unavailable();
        }
        const int budgetMs = isLazyHost(focus.Get()) ? kLazyHostWarmUpBudgetMs : kDefaultRetryBudgetMs;
        if (timer.hasExpired(budgetMs)) {
            return result;
        }
        QThread::msleep(kRetryIntervalMs);
    }
}
