package de.audi.tghu.hmi.view;

import de.audi.atip.hmi.view.IPartialPopup;

/**
 * Where the visible partial popups (volume and the like) are, for the
 * Android Auto screen's backdrop: their background bitmaps are partly
 * transparent, made for Audi's dark screens, and the popup is hard to read
 * over the video. PartialPopupManager.currentVisiblePopups is protected,
 * hence this helper in the manager's own package.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public final class AndroidAutoPopups {
    private AndroidAutoPopups() {
    }

    /** The union of the visible popups' bounds {x, y, w, h}, or null if none. */
    public static int[] visibleBounds(PartialPopupManager pm) {
        if (pm == null || pm.currentVisiblePopups == null) {
            return null;
        }
        int x0 = Integer.MAX_VALUE, y0 = Integer.MAX_VALUE;
        int x1 = Integer.MIN_VALUE, y1 = Integer.MIN_VALUE;
        IPartialPopup[] v = pm.currentVisiblePopups;
        for (int i = 0; i < v.length; i++) {
            if (!(v[i] instanceof AbstractWidget)) {
                continue;
            }
            AbstractWidget w = (AbstractWidget) v[i];
            if (w.getWidth() <= 0 || w.getHeight() <= 0) {
                continue;
            }
            x0 = Math.min(x0, w.getX());
            y0 = Math.min(y0, w.getY());
            x1 = Math.max(x1, w.getX() + w.getWidth());
            y1 = Math.max(y1, w.getY() + w.getHeight());
        }
        if (x1 <= x0 || y1 <= y0) {
            return null;
        }
        return new int[]{x0, y0, x1 - x0, y1 - y0};
    }
}
