package de.audi.tghu.fwhmi;

import de.audi.atip.base.Framework;
import de.audi.atip.hmi.modelaccess.ChoiceModelApp;
import de.audi.atip.sysapp.SysApp;
import de.audi.atip.hmi.event.KeyEvent;
import de.audi.tghu.navi.app.cluster.ClusterService;
import de.audi.tghu.navi.app.command.DSIResponseContainer;
import java.io.BufferedReader;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.Socket;

/**
 * TCP control client connecting P1001 HMI to android_auto on 127.0.0.1:37001.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public final class AndroidAutoLink {
    public static final int EV_SHOW = 1090;
    public static final int EV_HIDE = 1091;
    public static final int EV_END = 1092;
    /** Fired by the Main Menu's former Audi connect tile (AndroidAutoMenuPatch). */
    public static final int EV_MENU = 1093;
    /** The "Audi connect" text id (Main Menu tooltip), shown as "Android Auto". */
    public static final int TEXT_AUDI_CONNECT = 7126;
    public static final int SCREEN_ID = 213;

    private static final String HOST = "127.0.0.1";
    private static final int PORT = 37001;
    private static final long RECONNECT_MS = 2000L;
    private static final long LONG_PRESS_MS = 800L;
    private static final String LOG_PATH = "/tmp/aa-hmi.log";

    private static final Object LOCK = new Object();
    private static boolean started;
    private static Socket socket;
    private static OutputStream out;
    private static boolean sessionUp;
    private static boolean videoUp;
    private static boolean inScreen;
    private static int activeHardkey = 5; // KBD_FCC_NAV default
    private static boolean navActive;
    /** The first NAVTURN after each NAVSTATUS has been logged. */
    private static boolean navTurnLogged;
    private static int progressDone;
    private static int progressTotal;
    private static boolean progressFailed;
    private static String progressText = "";

    // Long-press state (guarded by HOLD_LOCK)
    private static final Object HOLD_LOCK = new Object();
    private static int heldKey;
    private static int holdGen;
    private static boolean holdFired;

    private AndroidAutoLink() {
    }

    public static void start() {
        synchronized (LOCK) {
            if (started) {
                return;
            }
            started = true;
        }
        try {
            Thread t = new Thread(new Runnable() {
                public void run() {
                    runLoop();
                }
            }, "AndroidAutoLink");
            t.setDaemon(true);
            t.start();
            Thread n = new Thread(new Runnable() {
                public void run() {
                    dayNightLoop();
                }
            }, "AndroidAutoDayNight");
            n.setDaemon(true);
            n.setPriority(Thread.MIN_PRIORITY);
            n.start();
            log("started");
        } catch (Throwable t) {
            log("start failed: " + t);
        }
    }

    public static boolean isSessionUp() {
        synchronized (LOCK) {
            return sessionUp;
        }
    }

    public static boolean isVideoUp() {
        synchronized (LOCK) {
            return videoUp;
        }
    }

    public static boolean isInScreen() {
        synchronized (LOCK) {
            return inScreen;
        }
    }

    public static int getActiveHardkey() {
        synchronized (LOCK) {
            return activeHardkey;
        }
    }

    public static void onEntered(boolean entered) {
        synchronized (LOCK) {
            inScreen = entered;
        }
        log("inScreen=" + entered);
    }

    public static void log(String msg) {
        FileWriter fw = null;
        try {
            fw = new FileWriter(LOG_PATH, true);
            fw.write(String.valueOf(System.currentTimeMillis()));
            fw.write(' ');
            fw.write(msg);
            fw.write('\n');
            fw.flush();
        } catch (Throwable ignored) {
        } finally {
            if (fw != null) {
                try {
                    fw.close();
                } catch (Throwable ignored) {
                }
            }
        }
    }

    private static void runLoop() {
        while (true) {
            Socket s = null;
            boolean connected = false;
            try {
                s = new Socket(HOST, PORT);
                try {
                    s.setTcpNoDelay(true);
                } catch (Throwable ignored) {
                }
                OutputStream os = s.getOutputStream();
                BufferedReader br = new BufferedReader(new InputStreamReader(s.getInputStream(), "UTF-8"));
                synchronized (LOCK) {
                    socket = s;
                    out = os;
                }
                connected = true;
                log("connected to " + HOST + ":" + PORT);
                String line;
                while ((line = br.readLine()) != null) {
                    handleLine(line);
                }
                log("disconnected (EOF)");
            } catch (Throwable t) {
                // android_auto not running yet or connection dropped; retry quietly
            } finally {
                closeSocket(s);
                if (connected) {
                    onDisconnect();
                }
            }
            try {
                Thread.sleep(RECONNECT_MS);
            } catch (InterruptedException ignored) {
            }
        }
    }

    /** Audi's map view, system model 283: 0 day, 1 night (Context.z, called by switchDayNight). */
    private static final int MODEL_DAY_NIGHT = 283;
    private static final int DAY_NIGHT_POLL_MS = 2000;

    /**
     * Passes Audi's map day/night view on to android_auto as "NIGHT 0|1": the
     * map's own decision from its setup (day / night / automatic) and, in
     * automatic, the car's light signal. Sent when it changes and once on each
     * new connection.
     */
    private static void dayNightLoop() {
        int sent = -1;
        OutputStream sentTo = null;
        while (true) {
            try {
                Thread.sleep(DAY_NIGHT_POLL_MS);
                int v = ((ChoiceModelApp) SysApp.getInstance().getModelBank().getModel(MODEL_DAY_NIGHT)).getValue();
                if (v != 0 && v != 1) {
                    continue;
                }
                OutputStream os;
                synchronized (LOCK) {
                    os = out;
                }
                if (os == null) {
                    sentTo = null;
                    continue;
                }
                if (v != sent || os != sentTo) {
                    send(v == 1 ? "NIGHT 1" : "NIGHT 0");
                    log("map view " + (v == 1 ? "night" : "day") + " -> NIGHT " + v);
                    sent = v;
                    sentTo = os;
                }
            } catch (Throwable t) {
                // the model bank not up yet: try again
            }
        }
    }

    private static void closeSocket(Socket s) {
        synchronized (LOCK) {
            if (socket == s) {
                socket = null;
                out = null;
            }
        }
        if (s != null) {
            try {
                s.close();
            } catch (Throwable ignored) {
            }
        }
    }

    private static void onDisconnect() {
        AndroidAutoAudio.releaseAll();
        boolean wasInScreen;
        boolean wasNavActive;
        synchronized (LOCK) {
            // keep the "connect a phone" placeholder open when no session was up
            wasInScreen = inScreen && sessionUp;
            sessionUp = false;
            videoUp = false;
            wasNavActive = navActive;
            navActive = false;
        }
        if (wasNavActive) {
            postNavStatus(0);
        }
        if (wasInScreen) {
            postSMEvent(EV_END);
        }
        postVideoChanged(false);
        postSessionChanged(false);
    }

    public static void send(String line) {
        OutputStream os;
        Socket s;
        synchronized (LOCK) {
            os = out;
            s = socket;
        }
        if (os == null || line == null) {
            return;
        }
        try {
            byte[] data = (line + "\n").getBytes("UTF-8");
            synchronized (LOCK) {
                if (out != os) {
                    return;
                }
                os.write(data);
                os.flush();
            }
        } catch (IOException e) {
            closeSocket(s);
        } catch (Throwable ignored) {
        }
    }

    public static void sendShown(boolean shown) {
        send(shown ? "SHOWN 1" : "SHOWN 0");
    }

    public static void sendKeyPress(int code) {
        send("K P " + code + " 0 0");
    }

    public static void sendKeyRelease(int code) {
        send("K R " + code + " 0 0");
    }

    public static void sendRotary(int dir, int steps) {
        send("K T 0 " + dir + " " + steps);
    }

    public static void sendJoystick(int dir) {
        send("K M 0 " + dir + " 0");
    }

    private static boolean touchSeen;

    /**
     * The touch pad on the AA screen (KbdHandlerDSI posts it as touch-screen
     * events): 'D' down / 'U' up at (x, y), 'M' move from (x, y) to (x2, y2).
     * android_auto turns strokes into D-pad swipes (swipe.h).
     */
    public static void sendTouch(char kind, int x, int y, int x2, int y2) {
        if (!touchSeen) {
            touchSeen = true;
            log("touch pad: first event " + kind + " " + x + "," + y);
        }
        if (kind == 'M') {
            send("T M " + x + " " + y + " " + x2 + " " + y2);
        } else {
            send("T " + kind + " " + x + " " + y);
        }
    }

    private static void handleLine(String raw) {
        try {
            int start = 0;
            int len = raw.length();
            while (start < len && raw.charAt(start) == ' ') {
                start++;
            }
            if (start >= len) {
                return;
            }
            String line = start == 0 ? raw : raw.substring(start);

            if (line.equals("SESSION 1")) {
                boolean shown;
                synchronized (LOCK) {
                    sessionUp = true;
                    shown = inScreen;
                }
                log("SESSION 1");
                if (shown) {
                    // entered the placeholder before the phone connected
                    sendShown(true);
                }
                postSessionChanged(true);
            } else if (line.equals("SESSION 0")) {
                boolean wasInScreen;
                boolean wasNavActive;
                synchronized (LOCK) {
                    wasInScreen = inScreen && sessionUp;
                    sessionUp = false;
                    videoUp = false;
                    wasNavActive = navActive;
                    navActive = false;
                }
                log("SESSION 0");
                postSessionChanged(false);
                if (wasNavActive) {
                    postNavStatus(0);
                }
                postVideoChanged(false);
                if (wasInScreen) {
                    postSMEvent(EV_END);
                }
            } else if (line.equals("VIDEO 1")) {
                synchronized (LOCK) {
                    videoUp = true;
                }
                log("VIDEO 1");
                postVideoChanged(true);
            } else if (line.equals("VIDEO 0")) {
                synchronized (LOCK) {
                    videoUp = false;
                }
                log("VIDEO 0");
                postVideoChanged(false);
            } else if (line.equals("SHOW")) {
                boolean enter;
                synchronized (LOCK) {
                    enter = sessionUp && !inScreen;
                }
                if (enter) {
                    postSMEvent(EV_SHOW);
                }
            } else if (line.equals("HIDE")) {
                boolean leave;
                synchronized (LOCK) {
                    leave = inScreen;
                }
                log("HIDE (inScreen=" + leave + ")");
                if (leave) {
                    postSMEvent(EV_HIDE);
                }
            } else if (line.startsWith("PROGRESS ")) {
                handleProgress(line.substring(9));
            } else if (line.startsWith("NAVSTATUS ")) {
                int st = parseIntSafe(line.substring(10).trim(), 0);
                boolean active = (st == 1 || st == 2);
                synchronized (LOCK) {
                    navActive = active;
                }
                postNavStatus(st);
            } else if (line.startsWith("NAVTURN ")) {
                handleNavTurn(line.substring(8));
            } else if (line.startsWith("NAVDIST ")) {
                final int distM = parseIntSafe(line.substring(8).trim(), -1);
                invokeLaterSafe(new Runnable() {
                    public void run() {
                        try {
                            if (isExternalNavAllowed()) {
                                ClusterService.getInstance().updateExternalManeuverDistance(distM);
                            }
                        } catch (Throwable ignored) {
                        }
                    }
                });
            } else if (line.startsWith("NAVDEST ")) {
                String rest = line.substring(8).trim();
                int sp = rest.indexOf(' ');
                if (sp > 0) {
                    final int destM = parseIntSafe(rest.substring(0, sp).trim(), 0);
                    final int destS = parseIntSafe(rest.substring(sp + 1).trim(), 0);
                    invokeLaterSafe(new Runnable() {
                        public void run() {
                            try {
                                if (isExternalNavAllowed()) {
                                    ClusterService.getInstance().updateExternalTravel(destM, destS);
                                }
                            } catch (Throwable ignored) {
                            }
                        }
                    });
                }
            } else if (line.startsWith("NAVROAD ")) {
                final String road = line.substring(8);
                invokeLaterSafe(new Runnable() {
                    public void run() {
                        try {
                            if (isExternalNavAllowed()) {
                                ClusterService.getInstance().updateCurrentStreet(road);
                            }
                        } catch (Throwable ignored) {
                        }
                    }
                });
            } else if (line.startsWith("AM ")) {
                AndroidAutoAudio.handle(line.substring(3));
            }
            // AAM STATE / AAM META accepted and ignored until Phase 3 media UI
        } catch (Throwable t) {
            log("handleLine error: " + t);
        }
    }

    /** "<done> <total> <failed 0|1> <text>" from android_auto's connection steps. */
    private static void handleProgress(String rest) {
        int a = rest.indexOf(' ');
        int b = a < 0 ? -1 : rest.indexOf(' ', a + 1);
        int c = b < 0 ? -1 : rest.indexOf(' ', b + 1);
        if (c < 0) {
            return;
        }
        final int done = parseIntSafe(rest.substring(0, a), 0);
        final int total = parseIntSafe(rest.substring(a + 1, b), 0);
        final boolean failed = parseIntSafe(rest.substring(b + 1, c), 0) != 0;
        final String text = rest.substring(c + 1);
        synchronized (LOCK) {
            progressDone = done;
            progressTotal = total;
            progressFailed = failed;
            progressText = text;
        }
        log("PROGRESS " + done + "/" + total + (failed ? " failed " : " ") + text);
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    AndroidAutoScreen.onProgress(done, total, failed, text);
                } catch (Throwable ignored) {
                }
            }
        });
    }

    /** The last connection progress: {done, total, failed 0|1}; text via getProgressText. */
    public static int[] getProgress() {
        synchronized (LOCK) {
            return new int[]{progressDone, progressTotal, progressFailed ? 1 : 0};
        }
    }

    public static String getProgressText() {
        synchronized (LOCK) {
            return progressText;
        }
    }

    private static void handleNavTurn(String rest) {
        int sp = rest.indexOf(' ');
        String csv = sp >= 0 ? rest.substring(0, sp) : rest;
        final String road = sp >= 0 ? rest.substring(sp + 1) : "";
        final short[] rgi = frameRgi(parseRgiCsv(csv));
        if (rgi == null) {
            return;
        }
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    boolean allowed = isExternalNavAllowed();
                    ClusterService cs = ClusterService.getInstance();
                    if (allowed) {
                        cs.updateRGIString(rgi);
                        cs.updateTurnToStreet(road);
                    }
                    boolean first;
                    synchronized (LOCK) {
                        first = !navTurnLogged;
                        navTurnLogged = true;
                    }
                    if (first) {
                        log("NAVTURN first since NAVSTATUS: " + (allowed ? "sent" : "not allowed")
                                + "," + clusterState(cs));
                    }
                } catch (Throwable t) {
                    log("NAVTURN failed: " + t);
                }
            }
        });
    }

    /**
     * The arrow as the cluster takes it: {220, length, string...}. P1001's
     * ClusterService passes the array on as it is (only an empty one becomes
     * {220, 0, 0}), so NavCore's strings come framed, and the cluster wants
     * byte 0 = 0xdc and byte 1 = the length (mmi3g-endgame's
     * MMI3GApplication notes). MMI-3G-Plus-reloaded sends this frame and
     * sees the arrows on the car.
     */
    private static short[] frameRgi(short[] e) {
        if (e == null || e.length == 0 || e.length > 253) {
            return null;
        }
        short[] s = new short[e.length + 2];
        s[0] = 220;
        s[1] = (short) e.length;
        for (int i = 0; i < e.length; i++) {
            s[i + 2] = e[i];
        }
        return s;
    }

    private static short[] parseRgiCsv(String csv) {
        if (csv == null || csv.length() == 0) {
            return null;
        }
        int count = 1;
        for (int i = 0; i < csv.length(); i++) {
            if (csv.charAt(i) == ',') {
                count++;
            }
        }
        short[] out = new short[count];
        int idx = 0;
        int start = 0;
        int len = csv.length();
        while (start <= len && idx < count) {
            int comma = csv.indexOf(',', start);
            String tok = comma >= 0 ? csv.substring(start, comma) : csv.substring(start);
            int val = parseIntSafe(tok.trim(), 0);
            if (val < 0) {
                val = 0;
            } else if (val > 255) {
                val = 255;
            }
            out[idx++] = (short) val;
            if (comma < 0) {
                break;
            }
            start = comma + 1;
        }
        return out;
    }

    /** ClusterViewMode's state on one line, for the log. */
    private static String clusterState(ClusterService cs) {
        try {
            return cs.getClusterViewMode().toString().replace('\n', ',');
        } catch (Throwable t) {
            return " view mode: " + t;
        }
    }

    private static boolean isExternalNavAllowed() {
        boolean active;
        synchronized (LOCK) {
            active = navActive;
        }
        if (!active) {
            return false;
        }
        return !DSIResponseContainer.getInstance().isRgActive();
    }

    private static void postNavStatus(final int status) {
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    boolean active = (status == 1 || status == 2);
                    boolean rg = DSIResponseContainer.getInstance().isRgActive();
                    ClusterService cs = ClusterService.getInstance();
                    if (active) {
                        if (!rg) {
                            cs.setExternalGuidance(true);
                        }
                    } else {
                        cs.setExternalGuidance(false);
                    }
                    synchronized (LOCK) {
                        navTurnLogged = false;
                    }
                    log("NAVSTATUS " + status + ": stock guidance " + rg + ", external "
                            + cs.isExternalGuidance() + "," + clusterState(cs));
                } catch (Throwable t) {
                    log("NAVSTATUS " + status + " failed: " + t);
                }
            }
        });
    }

    private static void postVideoChanged(final boolean on) {
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    AndroidAutoScreen.onVideoChanged(on);
                } catch (Throwable ignored) {
                }
            }
        });
    }

    private static void postSessionChanged(final boolean up) {
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    AndroidAutoScreen.onSessionChanged(up);
                } catch (Throwable ignored) {
                }
            }
        });
    }

    /** Stock ids of the Main Menu tile's bitmaps (normal, dimmed, highlight). */
    private static final int TILE_ICON_FIRST = 9088;
    private static final int TILE_ICON_LAST = 9090;

    /**
     * The Android Auto tile's own icon for the stock Audi connect bitmaps
     * (aa_icons/<id>.png in aa_hmi.jar, tools/icons). Returns null for other
     * ids or on any failure, so FwHMI falls back to the stock image.
     */
    public static Object loadTileIcon(int id, int terminal, boolean cache, int w, int h) {
        if (id < TILE_ICON_FIRST || id > TILE_ICON_LAST) {
            return null;
        }
        InputStream in = null;
        try {
            ClassLoader cl = ClassLoader.getSystemClassLoader();
            in = cl != null ? cl.getResourceAsStream("aa_icons/" + id + ".png") : null;
            if (in == null) {
                in = AndroidAutoLink.class.getResourceAsStream("/aa_icons/" + id + ".png");
            }
            if (in == null) {
                log("tile icon " + id + ": not in the jar, stock image");
                return null;
            }
            Object img = HMITerminalRegistry.getTerminal(terminal).getImageLoader()
                    .loadHybridImageViaInputStream(id, in, cache, w, h, terminal);
            log("tile icon " + id + ": loaded");
            return img;
        } catch (Throwable t) {
            log("tile icon " + id + " failed: " + t);
            return null;
        } finally {
            if (in != null) {
                try {
                    in.close();
                } catch (Throwable ignored) {
                }
            }
        }
    }

    /** Leaves the Android Auto screen (back to the history state). */
    public static void requestHide() {
        postSMEvent(EV_HIDE);
    }

    private static void postSMEvent(final int eventId) {
        invokeLaterSafe(new Runnable() {
            public void run() {
                try {
                    log("fireSMEvent(" + eventId + ")");
                    Framework.getHMIService().fireSMEvent(0, eventId);
                    log("fireSMEvent(" + eventId + ") returned");
                } catch (Throwable t) {
                    log("fireSMEvent(" + eventId + ") failed: " + t);
                }
            }
        });
    }

    private static void invokeLaterSafe(Runnable r) {
        try {
            // Never trigger EventQueue.getInstance() before FwHMI initializes TghuEventQueue2.
            if (EventQueue.instance == null) {
                return;
            }
            EventQueue.invokeLater(r);
        } catch (Throwable t) {
            log("invokeLater failed: " + t);
        }
    }

    private static int parseIntSafe(String s, int fallback) {
        try {
            return Integer.parseInt(s);
        } catch (Throwable t) {
            return fallback;
        }
    }

    /**
     * MENU: HMI keycode 34 (logged on the car; ApplicationManagerGUI binds it
     * to button 14, which fires event 107 -> state 214 -> the Main Menu).
     * 8 is the older SETUP key (KBD_FCC_SET, SM_EVENT_SETUP 111); handled the
     * same in case a panel has it.
     */
    private static final int KEY_MENU = 34;
    private static final int KEY_SETUP = 8;
    private static final int KEY_PTT = 18;
    /**
     * The mute keys stay with the stock HMI, so mute works as without
     * Android Auto: the volume knob's press (KeyEvent INC_VOL_ENTER 16) and
     * the steering wheel's roller presses (INC_ROLLER_LEFT 20 /
     * INC_ROLLER_RIGHT 21; one of them is the wheel's mute).
     */
    private static final int KEY_VOL_PRESS = 16;
    private static final int KEY_ROLLER_LEFT = 20;
    private static final int KEY_ROLLER_RIGHT = 21;

    private static boolean isStockKey(int code) {
        return code == KEY_VOL_PRESS || code == KEY_ROLLER_LEFT || code == KEY_ROLLER_RIGHT;
    }

    /**
     * Starts the long-press timer for a held key. When it fires before the
     * release, the stock press is dispatched (falls through to the native HMI).
     */
    private static void startHold(final KeyEvent ev, final KeyEventDistributor dist) {
        final int code = ev.getKeyCode();
        final int gen;
        synchronized (HOLD_LOCK) {
            heldKey = code;
            holdFired = false;
            gen = ++holdGen;
        }
        try {
            Thread timer = new Thread(new Runnable() {
                public void run() {
                    try {
                        Thread.sleep(LONG_PRESS_MS);
                    } catch (InterruptedException e) {
                        return;
                    }
                    boolean fire;
                    synchronized (HOLD_LOCK) {
                        fire = (heldKey == code && holdGen == gen && !holdFired);
                        if (fire) {
                            holdFired = true;
                        }
                    }
                    if (fire) {
                        log("long press " + code + " -> native HMI");
                        invokeLaterSafe(new Runnable() {
                            public void run() {
                                try {
                                    dist.dispatchRawKeyPressed(ev);
                                } catch (Throwable ignored) {
                                }
                            }
                        });
                    }
                }
            }, "AAKeyHold");
            timer.setDaemon(true);
            timer.start();
        } catch (Throwable ignored) {
        }
    }

    private static void removePopins() {
        try {
            Framework.getHMIService().removeAllPopins(0);
        } catch (Throwable ignored) {
        }
    }

    /**
     * Key interception called from KeyEventDistributor.keyPressed.
     * Returns true when Android Auto consumes the event.
     *
     * On the AA screen every key goes to Android Auto, except a long MENU
     * press (LONG_PRESS_MS), which opens the native HMI's menu. Outside it,
     * every key is left to the stock HMI.
     */
    public static boolean handleKeyPressed(final KeyEvent ev, final KeyEventDistributor dist) {
        try {
            if (!isSessionUp() || !isInScreen()) {
                return false;
            }
            int code = ev.getKeyCode();
            if (isStockKey(code)) {
                log("key " + code + " -> native HMI (mute)");
                return false;
            }
            // Short PTT (18) triggers Google Assistant on press
            if (code == KEY_PTT) {
                sendKeyPress(KEY_PTT);
                sendKeyRelease(KEY_PTT);
                return true;
            }
            log("key " + code);
            // MENU: short press goes to AA on release, long press to the native menu
            if (code == KEY_MENU || code == KEY_SETUP) {
                startHold(ev, dist);
                return true;
            }
            removePopins();
            sendKeyPress(code);
            return true;
        } catch (Throwable t) {
            log("handleKeyPressed error: " + t);
        }
        return false;
    }

    /**
     * Key interception called from KeyEventDistributor.keyReleased.
     * Returns true when Android Auto consumes the event.
     */
    public static boolean handleKeyReleased(KeyEvent ev, KeyEventDistributor dist) {
        try {
            int code = ev.getKeyCode();
            if (isStockKey(code)) {
                return false;
            }
            boolean wasHeld = false;
            boolean alreadyFired = false;
            synchronized (HOLD_LOCK) {
                if (heldKey == code && code != 0) {
                    wasHeld = true;
                    alreadyFired = holdFired;
                    heldKey = 0;
                    holdGen++;
                }
            }
            if (wasHeld) {
                if (!alreadyFired && isSessionUp()) {
                    removePopins();
                    sendKeyPress(code);
                    sendKeyRelease(code);
                    return true;
                }
                // Long press already dispatched stock keyPressed; allow release through
                return false;
            }
            if (!isSessionUp() || !isInScreen()) {
                return false;
            }
            if (code == KEY_PTT) {
                return true;
            }
            sendKeyRelease(code);
            return true;
        } catch (Throwable t) {
            log("handleKeyReleased error: " + t);
        }
        return false;
    }
}
