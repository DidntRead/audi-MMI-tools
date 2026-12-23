package de.audi.tghu.hmi.view;

import java.util.ArrayList;

/**
 * Retargets the Main Menu's "Audi connect" tile (screen 59, mainGroupsWizard)
 * to Android Auto. Lives in de.audi.tghu.hmi.view to reach the protected
 * AbstractWidget.event / bitmapIndices / children fields.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public final class AndroidAutoMenuPatch {
    /** Main Menu screen id (SystemScreenFactory case 59). */
    public static final int MAIN_MENU_SCREEN = 59;
    /** SMEvent.MAIN_APPLICATION_WIZARD_AUDI_CONNECT */
    private static final int EV_AUDI_CONNECT = 1350;
    /** SMEvent.MAIN_APPLICATION_WIZARD_INFO (also used by an Audi connect variant tile) */
    private static final int EV_INFO = 1206;
    /** The Audi connect tile bitmap (normal state). */
    private static final int BMP_AUDI_CONNECT = 9088;

    private AndroidAutoMenuPatch() {
    }

    /** Returns the number of buttons retargeted to newEvent. */
    public static int patch(Object root, int newEvent) {
        if (!(root instanceof AbstractWidget)) {
            return 0;
        }
        return walk((AbstractWidget) root, newEvent, 0);
    }

    private static int walk(AbstractWidget w, int newEvent, int depth) {
        int n = 0;
        if (w instanceof ButtonWidget && isAudiConnect(w)) {
            w.event = newEvent;
            n++;
        }
        ArrayList kids = w.children;
        if (kids == null || depth > 16) {
            return n;
        }
        for (int i = 0; i < kids.size(); i++) {
            Object k = kids.get(i);
            if (k instanceof AbstractWidget) {
                n += walk((AbstractWidget) k, newEvent, depth + 1);
            }
        }
        return n;
    }

    private static boolean isAudiConnect(AbstractWidget w) {
        if (w.event == EV_AUDI_CONNECT) {
            return true;
        }
        if (w.event != EV_INFO || w.bitmapIndices == null) {
            return false;
        }
        for (int i = 0; i < w.bitmapIndices.length; i++) {
            if (w.bitmapIndices[i] == BMP_AUDI_CONNECT) {
                return true;
            }
        }
        return false;
    }
}
