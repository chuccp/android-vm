package com.coke.target;

import android.app.Activity;
import android.content.Context;
import android.view.WindowInsetsController;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.webkit.WebView;
import android.widget.TextView;

import java.util.concurrent.atomic.AtomicInteger;

final class RuntimeInputUiProbe {
    private RuntimeInputUiProbe() {}

    static void run(Context context) {
        RuntimeCompletionProbe.check("ui.system_bars_guest", () -> {
            if (!(context instanceof Activity)) {
                throw new AssertionError("non-Activity context");
            }
            WindowInsetsController controller =
                    ((Activity) context).getWindow().getInsetsController();
            if (controller == null) throw new AssertionError("null controller");
            AtomicInteger changes = new AtomicInteger();
            WindowInsetsController.OnControllableInsetsChangedListener listener =
                    (unused, typeMask) -> changes.incrementAndGet();
            controller.addOnControllableInsetsChangedListener(listener);
            int systemBars = android.view.WindowInsets.Type.systemBars();
            controller.hide(systemBars);
            controller.show(systemBars);
            controller.removeOnControllableInsetsChangedListener(listener);
            if (changes.get() == 0) throw new AssertionError("no callback");
        });
        RuntimeCompletionProbe.check("ui.system_bars_host", () -> {
            WindowInsetsController controller =
                    ((Activity) context).getWindow().getInsetsController();
            int beforeHide = hostAppliedCount(2);
            int beforeShow = hostAppliedCount(1);
            controller.hide(android.view.WindowInsets.Type.systemBars());
            controller.show(android.view.WindowInsets.Type.systemBars());
            waitUntil(() -> hostAppliedCount(2) > beforeHide
                    && hostAppliedCount(1) > beforeShow);
        });
        RuntimeCompletionProbe.check("ui.ime_contract", () -> {
            Class.forName("android.view.inputmethod.InputMethodManager");
            Class.forName("android.view.inputmethod.InputConnection");
            Class.forName("android.view.inputmethod.EditorInfo");
            InputMethodManager manager = (InputMethodManager)
                    context.getSystemService(Context.INPUT_METHOD_SERVICE);
            if (manager == null) throw new AssertionError("null InputMethodManager");
            TextView editor = new TextView(context);
            EditorInfo info = new EditorInfo();
            info.inputType = android.text.InputType.TYPE_CLASS_TEXT;
            if (!manager.showSoftInput(editor, 0) ||
                    !manager.hideSoftInputFromWindow(null, 0)) {
                throw new AssertionError("IME local show/hide state");
            }
        });
        RuntimeCompletionProbe.check("ui.ime_host", () -> {
            InputMethodManager manager = (InputMethodManager)
                    context.getSystemService(Context.INPUT_METHOD_SERVICE);
            TextView editor = new TextView(context);
            int beforeShow = hostAppliedCount(4);
            int beforeHide = hostAppliedCount(5);
            manager.showSoftInput(editor, 0);
            manager.hideSoftInputFromWindow(null, 0);
            waitUntil(() -> hostAppliedCount(4) > beforeShow
                    && hostAppliedCount(5) > beforeHide);
        });
        RuntimeCompletionProbe.check("ui.webview_lifecycle", () -> {
            WebView.setDataDirectorySuffix("nestvm-runtime-probe");
            WebView webView = new WebView(context);
            webView.loadUrl("https://example.invalid/runtime-probe");
            if (!"https://example.invalid/runtime-probe".equals(webView.getUrl())) {
                throw new AssertionError("WebView URL state");
            }
            webView.destroy();
            webView.destroy();
            boolean destroyedLoadRejected = false;
            try {
                webView.loadUrl("about:blank");
            } catch (IllegalStateException expected) {
                destroyedLoadRejected = true;
            }
            if (!destroyedLoadRejected) {
                throw new AssertionError("destroyed WebView accepted loadUrl");
            }
            boolean duplicateSuffixRejected = false;
            try {
                WebView.setDataDirectorySuffix("second-suffix");
            } catch (IllegalStateException expected) {
                duplicateSuffixRejected = true;
            }
            if (!duplicateSuffixRejected) {
                throw new AssertionError("duplicate data-directory suffix accepted");
            }
        });
        RuntimeCompletionProbe.check("ui.accessibility_collection_info", () -> {
            AccessibilityNodeInfo node = AccessibilityNodeInfo.obtain();
            node.setCollectionInfo(AccessibilityNodeInfo.CollectionInfo.obtain(
                    3, 2, true,
                    AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_MULTIPLE));
            node.setCollectionItemInfo(AccessibilityNodeInfo.CollectionItemInfo.obtain(
                    1, 1, 0, 2, true, true));
            AccessibilityNodeInfo copy = AccessibilityNodeInfo.obtain(node);
            AccessibilityNodeInfo.CollectionInfo collection =
                    copy.getCollectionInfo();
            AccessibilityNodeInfo.CollectionItemInfo item =
                    copy.getCollectionItemInfo();
            if (collection == null || collection.getRowCount() != 3 ||
                    collection.getColumnCount() != 2 ||
                    !collection.isHierarchical() ||
                    collection.getSelectionMode() !=
                            AccessibilityNodeInfo.CollectionInfo.SELECTION_MODE_MULTIPLE ||
                    item == null || item.getRowIndex() != 1 ||
                    item.getRowSpan() != 1 ||
                    item.getColumnIndex() != 0 ||
                    item.getColumnSpan() != 2 ||
                    !item.isHeading() || !item.isSelected()) {
                throw new AssertionError("accessibility collection metadata");
            }
        });
        RuntimeCompletionProbe.check("ui.accessibility_manager", () -> {
            AccessibilityManager manager = (AccessibilityManager)
                    context.getSystemService(Context.ACCESSIBILITY_SERVICE);
            if (manager == null) {
                Class<?> type = Class.forName("android.view.accessibility.AccessibilityManager");
                manager = (AccessibilityManager) type
                        .getMethod("getInstance", Context.class)
                        .invoke(null, context);
            }
            if (manager.getInstalledAccessibilityServiceList() == null) {
                throw new AssertionError("null installed service list");
            }
            AccessibilityManager.AccessibilityStateChangeListener listener =
                    enabled -> {};
            manager.addAccessibilityStateChangeListener(listener);
            manager.removeAccessibilityStateChangeListener(listener);
        });
        RuntimeCompletionProbe.checkGap("ui.accessibility_event", () -> {
            TextView view = new TextView(context);
            view.setContentDescription("completion accessibility probe");
            view.setImportantForAccessibility(
                    android.view.View.IMPORTANT_FOR_ACCESSIBILITY_YES);
            view.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
        });
    }

    private static int hostAppliedCount(int kind) {
        try {
            return (Integer) Class.forName("android.view.VmHostWindowInsets")
                    .getMethod("appliedCount", int.class)
                    .invoke(null, kind);
        } catch (ReflectiveOperationException error) {
            throw new AssertionError("host UI bridge unavailable", error);
        }
    }

    private static void waitUntil(java.util.function.BooleanSupplier condition)
            throws InterruptedException {
        for (int attempt = 0; attempt < 100; attempt++) {
            if (condition.getAsBoolean()) return;
            Thread.sleep(20L);
        }
        throw new AssertionError("host UI request not applied");
    }
}
