package de.audi.tghu.fwhmi;

import de.audi.atip.audio.HMIAudioManagementListener;
import de.audi.atip.audio.HMIAudioManager;
import de.audi.atip.audio.HMIAudioService;
import de.audi.atip.base.Framework;
import de.audi.tghu.tone.app.audio.HMIAudioManagerImpl;
import org.osgi.framework.BundleContext;
import org.osgi.framework.ServiceReference;

/**
 * Audi's audio management for android_auto's car audio
 * (src/android_auto/car_audio.h): io-audio plays the navi output and records
 * the microphone only while a connection is up for them, and connections are
 * asked for here, in Java.
 *
 * android_auto -> here: "AM R c" request (then fade in once started),
 * "AM X c" release. Here -> android_auto: "AM START c", "AM FADED c",
 * "AM STOP c", "AM PAUSE c", "AM ERROR c e", "AM AVAIL 0|1".
 *
 * The requests go through client 13 (CLIENT_TTS_CAR), which nothing in
 * Audi's software uses (MMI-3G-Plus-reloaded's finding), and our listener
 * takes that client's listener place; one already there is kept and called
 * too. Every listener gets every connection's callbacks: only the ones for
 * connections android_auto holds are passed on, the rest are logged.
 * Java 1.1/1.2 compatible for IBM J9 2.3.
 */
final class AndroidAutoAudio implements HMIAudioManagementListener {
    private static final int CLIENT = 13;   // HMIAudioManager.CLIENT_TTS_CAR
    private static final int MAX_CONN = 1024;

    private static final Object LOCK = new Object();
    private static HMIAudioService service;
    /** The connections android_auto has asked for and not released. */
    private static final boolean[] held = new boolean[MAX_CONN];

    private final HMIAudioManagementListener previous;

    private AndroidAutoAudio(HMIAudioManagementListener previous) {
        this.previous = previous;
    }

    /** The service, set up on first use; null while audio management is not up yet. */
    private static HMIAudioService service() {
        synchronized (LOCK) {
            if (service != null) {
                return service;
            }
        }
        try {
            BundleContext bc = Framework.getBundleContext();
            ServiceReference ref = bc == null ? null : bc.getServiceReference("de.audi.atip.audio.HMIAudioManager");
            HMIAudioManager m = ref == null ? null : (HMIAudioManager) bc.getService(ref);
            if (m == null) {
                AndroidAutoLink.log("audio: HMIAudioManager not found");
                return null;
            }
            HMIAudioManagementListener prev = null;
            if (m instanceof HMIAudioManagerImpl) {
                prev = ((HMIAudioManagerImpl) m).listeners[CLIENT];
            }
            HMIAudioService s = m.getAudioService(CLIENT);
            AndroidAutoAudio l = new AndroidAutoAudio(prev instanceof AndroidAutoAudio ? null : prev);
            synchronized (LOCK) {
                service = s;
            }
            m.registerListener(l, CLIENT);
            AndroidAutoLink.log("audio: listening as client " + CLIENT
                    + (prev == null ? "" : " (keeping " + prev.getClass().getName() + ")"));
            return s;
        } catch (Throwable t) {
            AndroidAutoLink.log("audio: setup failed: " + t);
            return null;
        }
    }

    private static boolean isHeld(int c) {
        synchronized (LOCK) {
            return c >= 0 && c < MAX_CONN && held[c];
        }
    }

    /** An "AM ..." line from android_auto (after "AM "). */
    static void handle(String rest) {
        int sp = rest.indexOf(' ');
        if (sp < 0) {
            return;
        }
        String cmd = rest.substring(0, sp);
        int c;
        try {
            c = Integer.parseInt(rest.substring(sp + 1).trim());
        } catch (NumberFormatException e) {
            return;
        }
        if (c <= 0 || c >= MAX_CONN) {
            return;
        }
        HMIAudioService s = service();
        if (s == null) {
            if (cmd.equals("R")) {
                AndroidAutoLink.send("AM ERROR " + c + " -1");
            }
            return;
        }
        try {
            if (cmd.equals("R")) {
                synchronized (LOCK) {
                    held[c] = true;
                }
                int st = s.getStatus(c);
                AndroidAutoLink.log("audio: request " + c + " (status " + st + ")");
                s.requestConnection(c);
                if (st == HMIAudioService.CONN_STARTED || st == HMIAudioService.CONN_FADEDIN) {
                    // already up for someone: no start callback comes
                    AndroidAutoLink.send("AM START " + c);
                    s.fadeToConnection(c);
                }
            } else if (cmd.equals("X")) {
                boolean was;
                synchronized (LOCK) {
                    was = held[c];
                    held[c] = false;
                }
                if (was) {
                    AndroidAutoLink.log("audio: release " + c);
                    s.releaseConnection(c);
                }
            }
        } catch (Throwable t) {
            AndroidAutoLink.log("audio: " + cmd + " " + c + " failed: " + t);
            if (cmd.equals("R")) {
                AndroidAutoLink.send("AM ERROR " + c + " -2");
            }
        }
    }

    /** android_auto went away: give back what it held. */
    static void releaseAll() {
        HMIAudioService s;
        int[] list = new int[MAX_CONN];
        int n = 0;
        synchronized (LOCK) {
            s = service;
            for (int c = 0; c < MAX_CONN; c++) {
                if (held[c]) {
                    held[c] = false;
                    list[n++] = c;
                }
            }
        }
        for (int i = 0; i < n && s != null; i++) {
            try {
                AndroidAutoLink.log("audio: release " + list[i] + " (android_auto gone)");
                s.releaseConnection(list[i]);
            } catch (Throwable ignored) {
            }
        }
    }

    // HMIAudioManagementListener (audio management's thread)

    public void updateAMAvailable(boolean available) {
        AndroidAutoLink.log("audio: AM available " + available);
        AndroidAutoLink.send("AM AVAIL " + (available ? 1 : 0));
        if (previous != null) {
            try {
                previous.updateAMAvailable(available);
            } catch (Throwable ignored) {
            }
        }
    }

    public void startConnection(int conn, int terminal, int reason) {
        if (isHeld(conn)) {
            AndroidAutoLink.log("audio: started " + conn + " (terminal " + terminal + ", reason " + reason + ")");
            AndroidAutoLink.send("AM START " + conn);
            HMIAudioService s;
            synchronized (LOCK) {
                s = service;
            }
            try {
                if (s != null) {
                    s.fadeToConnection(conn);
                }
            } catch (Throwable t) {
                AndroidAutoLink.log("audio: fade to " + conn + " failed: " + t);
            }
        } else {
            AndroidAutoLink.log("audio: (other) started " + conn);
        }
        if (previous != null) {
            try {
                previous.startConnection(conn, terminal, reason);
            } catch (Throwable ignored) {
            }
        }
    }

    public void fadedIn(int conn, int terminal, int reason) {
        if (isHeld(conn)) {
            AndroidAutoLink.log("audio: faded in " + conn);
            AndroidAutoLink.send("AM FADED " + conn);
        }
        if (previous != null) {
            try {
                previous.fadedIn(conn, terminal, reason);
            } catch (Throwable ignored) {
            }
        }
    }

    public void stopConnection(int conn, int terminal, int reason) {
        if (isHeld(conn)) {
            AndroidAutoLink.log("audio: stopped " + conn + " (reason " + reason + ")");
            AndroidAutoLink.send("AM STOP " + conn);
        } else {
            AndroidAutoLink.log("audio: (other) stopped " + conn);
        }
        if (previous != null) {
            try {
                previous.stopConnection(conn, terminal, reason);
            } catch (Throwable ignored) {
            }
        }
    }

    public void pauseConnection(int conn, int terminal, int reason) {
        if (isHeld(conn)) {
            AndroidAutoLink.log("audio: paused " + conn + " (reason " + reason + ")");
            AndroidAutoLink.send("AM PAUSE " + conn);
        } else {
            AndroidAutoLink.log("audio: (other) paused " + conn);
        }
        if (previous != null) {
            try {
                previous.pauseConnection(conn, terminal, reason);
            } catch (Throwable ignored) {
            }
        }
    }

    public void errorConnection(int conn, int terminal, int reason, int error) {
        if (isHeld(conn)) {
            AndroidAutoLink.log("audio: error " + error + " on " + conn + " (reason " + reason + ")");
            AndroidAutoLink.send("AM ERROR " + conn + " " + error);
        } else {
            AndroidAutoLink.log("audio: (other) error " + error + " on " + conn);
        }
        if (previous != null) {
            try {
                previous.errorConnection(conn, terminal, reason, error);
            } catch (Throwable ignored) {
            }
        }
    }
}
