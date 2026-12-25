package de.audi.tghu.fwhmi;

import de.audi.atip.hmi.HMIService;
import de.audi.atip.hmi.event.JoystickEvent;
import de.audi.atip.hmi.event.KeyEvent;
import de.audi.atip.hmi.event.MoveEvent;
import de.audi.atip.hmi.event.TouchEvent;
import de.audi.atip.hmi.event.WheelButtonEvent;
import de.audi.tghu.hmi.view.AndroidAutoLabels;
import de.audi.tghu.hmi.view.AndroidAutoPopups;
import de.audi.tghu.hmi.view.DisplayControllerWidget;
import de.audi.atip.hmi.view.IPartialPopupManager;
import de.audi.tghu.hmi.view.LabelWidget;
import de.audi.tghu.hmi.view.PartialPopupManager;
import de.audi.tghu.hmi.view.ScreenWidget;
import de.audi.tghu.system.hmi.d4.FontFactory;
import fi.hybrid.a2dg.SolidPaint;
import java.util.ArrayList;

/**
 * Full-screen video host screen for Android Auto on P1001.
 * Switches between CONTEXT_DVD_VIDEO_ONLY (48) and CONTEXT_HMI_DVD_VIDEO (2)
 * when Audi's windows appear/disappear, so they show over the live video:
 * popins (climate, seats) and partial popups (volume and the like), which
 * the video-only context hides with the whole HMI layer.
 * Until the phone's video arrives it shows a "connect a phone" page: a
 * title and one line with the current connection step (android_auto's
 * PROGRESS lines). Without a session BACK leaves.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public class AndroidAutoScreen extends ScreenWidget {
    private static AndroidAutoScreen activeInstance;
    private boolean videoReady;
    private boolean popinsUp;
    /** popins or partial popups were up at the last check */
    private boolean windowsUp;
    private static boolean watching;
    private static final int WINDOW_POLL_MS = 150;
    private static final int PARTIAL_POPUP_SLOTS = 3;     // PartialPopupManager.getNumberOfSlots
    private final DisplayControllerWidget dc;
    private LabelWidget title;
    private LabelWidget hint;
    /** A dark box behind the partial popups (volume), which are see-through. */
    private LabelWidget backdrop;
    private int[] backdropAt;
    /** Dark grey, not black: black may be the key colour that shows the video. */
    private static final int COL_BACKDROP = 0xFF141414;

    private static final int COL_DONE = 0xFF5CCB7A;
    private static final int COL_CURRENT = 0xFFF0C040;
    private static final int COL_FAILED = 0xFFFF8070;
    private static final int COL_HINT = -7829368;

    /** DSIKeyPanel.RECOGNIZERMODE_MAP_PANNING: the touch pad reports moves. */
    private static final int RECOGNIZER_MAP_PANNING = 6;

    public AndroidAutoScreen(int screenId) {
        super(screenId);
        // ScreenWidget's default is RECOGNIZERMODE_RADIO (9): the touch pad
        // then shows the preset popup and sends keys 43-48 instead of moves
        this.setDesiredRecognizerMode(RECOGNIZER_MAP_PANNING);
        this.setPaints(new SolidPaint[][]{{new SolidPaint(0), new SolidPaint(0)}});
        try {
            SolidPaint[][] white = new SolidPaint[][]{{new SolidPaint(0), new SolidPaint(-1)}};
            this.title = new LabelWidget(0, 150, 800, 40);
            this.title.setAlignment(2, 5);
            this.title.setFonts(FontFactory.getFonts(1, 0));
            this.title.setPaints(white);
            this.title.setText("Android Auto");
            this.hint = new LabelWidget(0, 210, 800, 40);
            this.hint.setAlignment(2, 5);
            this.hint.setFonts(FontFactory.getFonts(0, 0));
            this.hint.setPaints(new SolidPaint[][]{{new SolidPaint(0), new SolidPaint(-7829368)}});
            this.hint.setText("Connect a phone by USB to start");
            this.add(this.title);
            this.add(this.hint);
            this.applyProgress();
            this.showPlaceholder(!AndroidAutoLink.isVideoUp());
        } catch (Throwable t) {
            this.title = null;
            this.hint = null;
            AndroidAutoLink.log("AndroidAutoScreen placeholder failed: " + t);
        }
        try {
            this.backdrop = new LabelWidget(0, 0, 1, 1);
            this.backdrop.setPaints(new SolidPaint[][]{{new SolidPaint(COL_BACKDROP), new SolidPaint(0)}});
            this.backdrop.setText("");
            this.backdrop.setVisible(false);
            this.add(this.backdrop);
        } catch (Throwable t) {
            this.backdrop = null;
            AndroidAutoLink.log("AndroidAutoScreen backdrop failed: " + t);
        }
        this.dc = new DisplayControllerWidget() {
            public int getModelContextID() {
                return getDesiredContextID();
            }

            public void activeContext(int contextId, int terminalId) {
                super.activeContext(contextId, terminalId);
                if (activeInstance == AndroidAutoScreen.this
                        && (contextId == HMIService.CONTEXT_DVD_VIDEO_ONLY
                            || contextId == HMIService.CONTEXT_HMI_DVD_VIDEO)) {
                    AndroidAutoLink.sendShown(true);
                }
            }
        };
        this.setDisplayController(this.dc);
    }

    int getDesiredContextID() {
        return (this.videoReady && !this.windowsUp)
                ? HMIService.CONTEXT_DVD_VIDEO_ONLY
                : HMIService.CONTEXT_HMI_DVD_VIDEO;
    }

    private static boolean hasPopins() {
        try {
            FwHMI hmi = FwHMI.getHMIServiceImpl();
            if (hmi != null) {
                ArrayList list = hmi.getPopins(0);
                return list != null && list.size() > 0;
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    /** A partial popup (volume and the like) visible on this screen's terminal. */
    private boolean partialPopupUp() {
        try {
            IPartialPopupManager m = this.terminal != null ? this.terminal.getPartialPopupManager() : null;
            if (m instanceof PartialPopupManager) {
                PartialPopupManager pm = (PartialPopupManager) m;
                for (int i = 0; i < PARTIAL_POPUP_SLOTS; i++) {
                    if (pm.hasVisiblePopupInSlot(i)) {
                        return true;
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    /** Puts the backdrop behind the visible partial popups, or hides it. */
    private void placeBackdrop(boolean partial) {
        if (this.backdrop == null) {
            return;
        }
        int[] at = null;
        try {
            IPartialPopupManager m = this.terminal != null ? this.terminal.getPartialPopupManager() : null;
            if (partial && m instanceof PartialPopupManager) {
                at = AndroidAutoPopups.visibleBounds((PartialPopupManager) m);
            }
        } catch (Throwable ignored) {
        }
        boolean same = at == null ? this.backdropAt == null
                : this.backdropAt != null && at[0] == this.backdropAt[0] && at[1] == this.backdropAt[1]
                        && at[2] == this.backdropAt[2] && at[3] == this.backdropAt[3];
        if (same) {
            return;
        }
        this.backdropAt = at;
        if (at != null) {
            this.backdrop.setBounds(at[0], at[1], at[2], at[3]);
            this.backdrop.setVisible(true);
            AndroidAutoLink.log("popup backdrop " + at[0] + "," + at[1] + " " + at[2] + "x" + at[3]);
        } else {
            this.backdrop.setVisible(false);
        }
        this.repaintNow();
    }

    /** Event thread: re-checks Audi's windows and switches the context on a change. */
    private void checkWindows(String why) {
        this.popinsUp = hasPopins();
        boolean partial = this.partialPopupUp();
        this.placeBackdrop(partial);
        boolean up = this.popinsUp || partial;
        if (up != this.windowsUp) {
            this.windowsUp = up;
            AndroidAutoLink.log("Audi window " + (up ? "up" : "gone") + " (" + why + ": popins "
                    + this.popinsUp + ", partial popup " + partial + ")");
            this.updateContext();
        }
    }

    /**
     * Partial popups are shown by their own manager (model updates, the state
     * machine), with no call that reaches this screen every time: while the
     * screen is connected, check every WINDOW_POLL_MS on the event thread.
     */
    private static synchronized void startWatching() {
        if (watching) {
            return;
        }
        watching = true;
        try {
            Thread t = new Thread(new Runnable() {
                public void run() {
                    Runnable check = new Runnable() {
                        public void run() {
                            AndroidAutoScreen s = activeInstance;
                            if (s != null) {
                                s.checkWindows("poll");
                            }
                        }
                    };
                    while (true) {
                        try {
                            Thread.sleep(WINDOW_POLL_MS);
                            if (activeInstance != null && EventQueue.instance != null) {
                                EventQueue.invokeLater(check);
                            }
                        } catch (Throwable ignored) {
                        }
                    }
                }
            }, "AndroidAutoWindows");
            t.setDaemon(true);
            t.start();
        } catch (Throwable t) {
            watching = false;
            AndroidAutoLink.log("window watch failed: " + t);
        }
    }

    public void showPartialPopups(int[] ids) {
        super.showPartialPopups(ids);
        this.checkWindows("show");
    }

    public void hidePartialPopups(int[] ids) {
        super.hidePartialPopups(ids);
        this.checkWindows("hide");
    }

    private static SolidPaint[][] paint(int colour) {
        return new SolidPaint[][]{{new SolidPaint(0), new SolidPaint(colour)}};
    }

    private boolean placeholderOn;

    /** Returns true when the placeholder's visibility changed. */
    private boolean showPlaceholder(boolean on) {
        boolean changed = this.placeholderOn != on;
        this.placeholderOn = on;
        if (this.title != null && this.title.isVisible() != on) {
            this.title.setVisible(on);
            changed = true;
        }
        if (this.hint != null && this.hint.isVisible() != on) {
            this.hint.setVisible(on);
            changed = true;
        }
        return changed;
    }

    /** Sets the step line from AndroidAutoLink's last PROGRESS. */
    private void applyProgress() {
        if (this.hint == null) {
            return;
        }
        int[] p = AndroidAutoLink.getProgress();
        int done = p[0];
        int total = p[1];
        boolean failed = p[2] != 0;
        String text = AndroidAutoLink.getProgressText();
        if (total <= 0 || done == 0 && !failed) {
            this.hint.setPaints(paint(COL_HINT));
            AndroidAutoLabels.setText(this.hint, "Connect a phone by USB to start");
        } else if (failed) {
            this.hint.setPaints(paint(COL_FAILED));
            AndroidAutoLabels.setText(this.hint, text + " failed - replug the phone");
        } else if (done >= total) {
            this.hint.setPaints(paint(COL_DONE));
            AndroidAutoLabels.setText(this.hint, text);
        } else {
            this.hint.setPaints(paint(COL_CURRENT));
            AndroidAutoLabels.setText(this.hint, "Step " + (done + 1) + " of " + total + ": " + text);
        }
    }

    public static void onProgress(int done, int total, boolean failed, String text) {
        AndroidAutoScreen s = activeInstance;
        if (s != null) {
            s.applyProgress();
            if (s.placeholderOn) {
                s.repaintNow();
            }
        }
    }

    public void connected(boolean reinit, int[] partialPopups) {
        this.videoReady = AndroidAutoLink.isVideoUp();
        this.popinsUp = hasPopins();
        this.windowsUp = this.popinsUp;
        this.applyProgress();
        this.showPlaceholder(!AndroidAutoLink.isVideoUp());
        super.connected(reinit, partialPopups);
        activeInstance = this;
        this.checkWindows("connected");
        startWatching();
        AndroidAutoLink.sendShown(true);
    }

    public void disconnecting() {
        AndroidAutoLink.log("AndroidAutoScreen.disconnecting");
        if (activeInstance == this) {
            activeInstance = null;
        }
        AndroidAutoLink.sendShown(false);
        super.disconnecting();
    }

    public static void onVideoChanged(boolean on) {
        AndroidAutoScreen s = activeInstance;
        if (s != null) {
            s.videoReady = on;
            // the page stays up until the video arrives (the last steps
            // happen after the session is up)
            boolean changed = s.showPlaceholder(!on);
            AndroidAutoLink.log("placeholder " + (on ? "off" : "on") + (changed ? "" : " (unchanged)"));
            s.updateContext();
            if (changed) {
                // setVisible(false) only clears the labels' drawables: without
                // a repaint the HMI layer keeps the text over the video
                s.repaintNow();
            }
        }
    }

    public static void onSessionChanged(boolean up) {
        AndroidAutoScreen s = activeInstance;
        if (s != null) {
            s.updateContext();
        }
    }

    private void repaintNow() {
        try {
            this.doCheckedRepaint();
        } catch (Throwable t) {
            AndroidAutoLink.log("AndroidAutoScreen repaint failed: " + t);
        }
    }

    public static void onPopinsChanged(int terminalId, boolean anyPopins) {
        AndroidAutoScreen s = activeInstance;
        if (terminalId == 0 && s != null) {
            s.popinsUp = anyPopins;
            s.checkWindows("popins");
        }
    }

    private void updateContext() {
        try {
            this.dc.switchToModelContext();
            if (getDesiredContextID() != HMIService.CONTEXT_DVD_VIDEO_ONLY || !AndroidAutoLink.isVideoUp()) {
                this.doCheckedRepaint();
            }
        } catch (Throwable t) {
            AndroidAutoLink.log("AndroidAutoScreen.updateContext failed: " + t);
        }
    }

    public void keyTurned(WheelButtonEvent ev) {
        try {
            if (ev != null && ev.getKeyCode() == 17 && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendRotary(ev.getDirection(), ev.getClickCount());
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.keyTurned(ev);
    }

    public void keyPressed(KeyEvent ev) {
        try {
            if (ev != null && !AndroidAutoLink.isSessionUp()) {
                // placeholder: BACK leaves, everything else stays stock
                if (ev.getKeyCode() == 15) {
                    AndroidAutoLink.requestHide();
                    ev.consume();
                    return;
                }
            } else if (ev != null && isForwardKey(ev.getKeyCode())) {
                AndroidAutoLink.sendKeyPress(ev.getKeyCode());
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.keyPressed(ev);
    }

    public void keyReleased(KeyEvent ev) {
        try {
            if (ev != null && !AndroidAutoLink.isSessionUp()) {
                if (ev.getKeyCode() == 15) {
                    ev.consume();
                    return;
                }
            } else if (ev != null && isForwardKey(ev.getKeyCode())) {
                AndroidAutoLink.sendKeyRelease(ev.getKeyCode());
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.keyReleased(ev);
    }

    // The touch pad reaches the current screen as touch-screen events
    // (KbdHandlerDSI -> IRootWindowImpl -> KeyEventDistributor). With a
    // session up they go to android_auto, which turns swipes into D-pad.
    public void touchScreenPressed(TouchEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendTouch('D', ev.getX(), ev.getY(), 0, 0);
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.touchScreenPressed(ev);
    }

    public void touchScreenPositionMoved(MoveEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendTouch('M', ev.startX(), ev.startY(), ev.endX(), ev.endY());
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.touchScreenPositionMoved(ev);
    }

    // The touch pad (DSI keyboard 9) reports finger down / up as TouchEvent
    // 10904 / 10905, which IRootWindowImpl delivers as touchPadPressed /
    // touchPadReleased; its moves still come as touchScreenPositionMoved.
    public void touchPadPressed(TouchEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendTouch('D', ev.getX(), ev.getY(), 0, 0);
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.touchPadPressed(ev);
    }

    public void touchPadReleased(TouchEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendTouch('U', ev.getX(), ev.getY(), 0, 0);
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.touchPadReleased(ev);
    }

    public void touchScreenReleased(TouchEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendTouch('U', ev.getX(), ev.getY(), 0, 0);
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.touchScreenReleased(ev);
    }

    public void keyMoved(JoystickEvent ev) {
        try {
            if (ev != null && AndroidAutoLink.isSessionUp()) {
                AndroidAutoLink.sendJoystick(ev.getDirection());
                ev.consume();
                return;
            }
        } catch (Throwable ignored) {
        }
        super.keyMoved(ev);
    }

    private static boolean isForwardKey(int code) {
        return code == 17 || code == 15 || code == 9 || code == 10 || code == 11 || code == 12;
    }
}
