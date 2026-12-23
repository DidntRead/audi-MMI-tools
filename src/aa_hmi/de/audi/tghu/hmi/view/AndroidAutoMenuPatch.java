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

    /**
     * Retargets the tile(s) to newEvent and keeps them enabled: the screen's
     * conditions (219, 579, 41865, -1) grey the tile out while Audi connect
     * is unavailable, so the tile is swapped for a proxy in those condition
     * lists that passes visibility through and ignores setEnabled.
     * Returns the number of buttons retargeted.
     */
    public static int patch(Object root, int newEvent) {
        if (!(root instanceof AbstractWidget)) {
            return 0;
        }
        ArrayList found = new ArrayList();
        walk((AbstractWidget) root, newEvent, 0, found);
        if (root instanceof ScreenWidget) {
            shield((ScreenWidget) root, found);
        }
        for (int i = 0; i < found.size(); i++) {
            ((AbstractWidget) found.get(i)).setEnabled(true);
        }
        return found.size();
    }

    private static void shield(ScreenWidget screen, ArrayList found) {
        AbstractWidget[][] cw = screen.conditionWidgets;
        if (cw == null) {
            return;
        }
        for (int f = 0; f < found.size(); f++) {
            ButtonWidget real = (ButtonWidget) found.get(f);
            EnabledProxy proxy = new EnabledProxy(real);
            for (int i = 0; i < cw.length; i++) {
                if (cw[i] == null) {
                    continue;
                }
                for (int j = 0; j < cw[i].length; j++) {
                    if (cw[i][j] == real) {
                        cw[i][j] = proxy;
                    }
                }
            }
        }
    }

    /** Stand-in for a tile in condition lists: visibility only, always enabled. */
    static final class EnabledProxy extends ButtonWidget {
        private final ButtonWidget real;

        EnabledProxy(ButtonWidget real) {
            super();
            this.real = real;
        }

        public void setVisible(boolean visible) {
            if (this.real != null) {
                this.real.setVisible(visible);
            }
        }

        public void setEnabled(boolean enabled) {
            if (this.real != null) {
                this.real.setEnabled(true);
            }
        }
    }

    private static void walk(AbstractWidget w, int newEvent, int depth, ArrayList found) {
        if (w instanceof ButtonWidget && isAudiConnect(w)) {
            w.event = newEvent;
            found.add(w);
        }
        ArrayList kids = w.children;
        if (kids == null || depth > 16) {
            return;
        }
        for (int i = 0; i < kids.size(); i++) {
            Object k = kids.get(i);
            if (k instanceof AbstractWidget) {
                walk((AbstractWidget) k, newEvent, depth + 1, found);
            }
        }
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
