package android.view;

import android.graphics.Rect;

/** Directional focus and nearest-touchable search over a live view hierarchy. */
public class FocusFinder {
    private static final FocusFinder INSTANCE = new FocusFinder();
    private final Rect source = new Rect();
    private final Rect candidate = new Rect();
    private final int[] location = new int[2];

    public static FocusFinder getInstance() { return INSTANCE; }

    public final View findNextFocus(ViewGroup root, View focused, int direction) {
        if (root == null) return null;
        if (focused != null) {
            focused.getDrawingRect(source);
            focused.getLocationInWindow(location);
            source.offset(location[0], location[1]);
        } else {
            root.getDrawingRect(source);
            root.getLocationInWindow(location);
            source.offset(location[0], location[1]);
        }
        return findNextFocusFromRect(root, source, direction);
    }

    public View findNextFocusFromRect(ViewGroup root, Rect rect, int direction) {
        if (root == null) return null;
        return findBest(root, rect == null ? new Rect() : rect, direction, null);
    }

    public View findNearestTouchable(ViewGroup root, int x, int y, int direction,
                                     int[] deltas) {
        if (root == null) return null;
        View best = null;
        double bestDistance = Double.MAX_VALUE;
        for (int i = 0; i < root.getChildCount(); i++) {
            View child = root.getChildAt(i);
            if (child == null || child.getVisibility() != View.VISIBLE) continue;
            child.getDrawingRect(candidate);
            child.getLocationInWindow(location);
            candidate.offset(location[0], location[1]);
            double dx = Math.max(candidate.left - x, Math.max(0, x - candidate.right));
            double dy = Math.max(candidate.top - y, Math.max(0, y - candidate.bottom));
            double distance = dx * dx + dy * dy;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = child;
            }
        }
        if (best != null && deltas != null && deltas.length >= 2) {
            deltas[0] = best.getLeft();
            deltas[1] = best.getTop();
        }
        return best;
    }

    public View findNextKeyboardNavigationCluster(View root, View current, int direction) {
        ViewGroup parent = current == null ? null : current.getParent() instanceof ViewGroup
                ? (ViewGroup) current.getParent() : null;
        return parent == null ? null : findNextFocus(parent, current, direction);
    }

    private View findBest(ViewGroup group, Rect from, int direction, View best) {
        double bestScore = best == null ? Double.MAX_VALUE : score(best, from, direction);
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child == null || child.getVisibility() != View.VISIBLE) continue;
            if (child instanceof ViewGroup) {
                View nested = findBest((ViewGroup) child, from, direction, best);
                if (nested != null) {
                    double nestedScore = score(nested, from, direction);
                    if (nestedScore < bestScore) {
                        best = nested;
                        bestScore = nestedScore;
                    }
                }
            }
            if (!child.isFocusable()) continue;
            double childScore = score(child, from, direction);
            if (childScore < bestScore) {
                best = child;
                bestScore = childScore;
            }
        }
        return best;
    }

    private double score(View candidateView, Rect from, int direction) {
        candidateView.getDrawingRect(candidate);
        candidateView.getLocationInWindow(location);
        candidate.offset(location[0], location[1]);
        boolean qualifies;
        double primary;
        double secondary;
        switch (direction) {
            case View.FOCUS_LEFT:
                qualifies = candidate.right <= from.left;
                primary = from.left - candidate.right;
                secondary = centerDistanceY();
                break;
            case View.FOCUS_RIGHT:
                qualifies = candidate.left >= from.right;
                primary = candidate.left - from.right;
                secondary = centerDistanceY();
                break;
            case View.FOCUS_UP:
                qualifies = candidate.bottom <= from.top;
                primary = from.top - candidate.bottom;
                secondary = centerDistanceX();
                break;
            case View.FOCUS_DOWN:
                qualifies = candidate.top >= from.bottom;
                primary = candidate.top - from.bottom;
                secondary = centerDistanceX();
                break;
            default:
                return Double.MAX_VALUE;
        }
        if (!qualifies) return Double.MAX_VALUE;
        return primary * 4.0 + secondary;
    }

    private double centerDistanceX() {
        return Math.abs(source.centerX() - candidate.centerX());
    }
    private double centerDistanceY() {
        return Math.abs(source.centerY() - candidate.centerY());
    }
}
