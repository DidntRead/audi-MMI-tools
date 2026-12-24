/*
 * Decompiled with CFR 0.152.
 */
package de.audi.tghu.fwhmi;

import de.audi.tghu.hmi.view.AndroidAutoMenuPatch;
import de.audi.atip.activator.AbstractFrameworkActivator;
import de.audi.atip.base.Framework;
import de.audi.atip.error.ErrorManager;
import de.audi.atip.hmi.HMIApplication;
import de.audi.atip.hmi.HMIBundle;
import de.audi.atip.hmi.HMIService;
import de.audi.atip.hmi.HMIServicePopin;
import de.audi.atip.hmi.HMIServiceSM;
import de.audi.atip.hmi.HMITerminal;
import de.audi.atip.hmi.ILegalDisclaimer;
import de.audi.atip.hmi.IRootWindow;
import de.audi.atip.hmi.event.ATIPEventListener;
import de.audi.atip.hmi.event.CombiInfoEvent;
import de.audi.atip.hmi.event.EnablePartialPopupsEvent;
import de.audi.atip.hmi.event.ModelUpdateEvent;
import de.audi.atip.hmi.event.SDSEvent;
import de.audi.atip.hmi.event.StateMachineEvent;
import de.audi.atip.hmi.model.AbstractModelBank;
import de.audi.atip.hmi.model.HMIModel;
import de.audi.atip.hmi.modelaccess.ButtonModelGUI;
import de.audi.atip.hmi.modelaccess.HMIModelGUI;
import de.audi.atip.hmi.view.HMIView;
import de.audi.atip.hmi.view.IAnimation;
import de.audi.atip.hmi.view.IAnimationController;
import de.audi.atip.hmi.view.IDisplayManager;
import de.audi.atip.hmi.view.IPartialPopupManager;
import de.audi.atip.hmi.view.PopinScreen;
import de.audi.atip.hmi.view.Screen;
import de.audi.atip.hmi.view.ScreenCache;
import de.audi.atip.i18n.I18NTarget;
import de.audi.atip.log.LogChannel;
import de.audi.atip.sysapp.SysConst;
import de.audi.tghu.fwhmi.ApplicationManagerGUI;
import de.audi.tghu.fwhmi.AudioAmplifierGUI;
import de.audi.tghu.fwhmi.DisplayManager;
import de.audi.tghu.fwhmi.EventFactory;
import de.audi.tghu.fwhmi.EventQueue;
import de.audi.tghu.fwhmi.FocusManager;
import de.audi.tghu.fwhmi.HMIDiagGateway;
import de.audi.tghu.fwhmi.HMITerminalRegistry;
import de.audi.tghu.fwhmi.IRootWindowImpl;
import de.audi.tghu.fwhmi.KbdHandlerDSI;
import de.audi.tghu.fwhmi.LegalDisclaimer;
import de.audi.tghu.fwhmi.LogManager;
import de.audi.tghu.fwhmi.SDSManagerGUI;
import de.audi.tghu.fwhmi.SharedHardkeysGUI;
import de.audi.tghu.fwhmi.TghuEventQueue2;
import de.audi.tghu.fwhmi.VirtualButtonMultiModelImpl;
import de.audi.tghu.fwhmi.VirtualGUI;
import de.audi.tghu.fwhmi.j;
import de.audi.tghu.fwhmi.k;
import de.audi.tghu.fwhmi.l;
import de.audi.tghu.fwhmi.m;
import de.audi.tghu.fwhmi.n;
import de.audi.tghu.fwhmi.o;
import de.audi.tghu.fwhmi.p;
import de.audi.tghu.fwhmi.q;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.Hashtable;
import org.dsi.ifc.base.DSIFatalException;
import org.dsi.ifc.base.DSINonFatalException;
import org.dsi.ifc.infotainmentrecorder.DSIInfotainmentRecorder;
import org.osgi.framework.BundleContext;
import org.osgi.framework.ServiceRegistration;
import org.osgi.util.tracker.ServiceTracker;
import org.osgi.util.tracker.ServiceTrackerCustomizer;

public class FwHMI
extends AbstractFrameworkActivator
implements HMIService,
HMIServicePopin,
HMIServiceSM,
I18NTarget {
    private static final boolean o;
    private static FwHMI p;
    private ServiceRegistration q;
    private ServiceRegistration r;
    private ServiceRegistration s;
    private ServiceRegistration t;
    private ServiceRegistration u;
    private ServiceTracker v;
    private ServiceTracker w;
    String a = null;
    int b = 0;
    protected static final LogChannel logHMIServiceHMI;
    protected static final LogChannel logHMIServiceMain;
    protected static final LogChannel logATIPEvent;
    protected static final LogChannel logBenchmark;
    protected static final LogChannel logDiashow;
    protected static final LogChannel logDisclaimer;
    private static final LogChannel x;
    private final IRootWindow[] y = new IRootWindow[6];
    private boolean z = false;
    private EventFactory A;
    EventQueue c;
    KbdHandlerDSI d;
    private DisplayManager B;
    private ILegalDisclaimer C;
    private HMIApplication[] D;
    private HMIBundle[] E;
    private Hashtable F;
    private final q[][] G = new q[6][];
    private final q[][] H = new q[6][];
    private final q[][] I = new q[6][];
    private final int[] J = new int[6];
    private final ArrayList[] K = new ArrayList[6];
    private final boolean[] L = new boolean[6];
    private static n[] M;
    private final IAnimation[] N = new IAnimation[6];
    private static final int[] O;
    private static final int[] P;
    private static final int[] Q;
    private static final int[] R;
    private final int[][] S = new int[6][];
    private final int[] T = new int[6];
    private final int[] U = new int[6];
    private final int[] V = new int[6];
    private AudioAmplifierGUI W;
    private HMIApplication X;
    private ApplicationManagerGUI Y;
    private HMIApplication Z;
    private SDSManagerGUI aa;
    private HMIApplication ab;
    private SharedHardkeysGUI ac;
    private FocusManager ad;
    private DSIInfotainmentRecorder ae = null;
    private ServiceTracker af;
    private m ag = null;
    private final Screen[] ah = new Screen[4];
    private final Object ai = new Object();
    private final ArrayList[][] aj = new ArrayList[6][];
    private final ArrayList[][] ak = new ArrayList[6][];
    static FwHMI e;
    private String al;
    static boolean f;
    private final ArrayList[] am = new ArrayList[6];
    private static o[] an;
    static Class g;
    static Class h;
    static Class i;
    static Class j;
    static Class k;
    static Class l;
    static Class m;
    static Class n;

    public static synchronized FwHMI getInstance() {
        if (p == null) {
            p = new FwHMI();
            p.startLastMode(Framework.getBundleContext());
            AbstractModelBank.setHMIservice(p);
        }
        return p;
    }

    private FwHMI() {
        super("FwHMI");
        for (int i2 = 0; i2 < 6; ++i2) {
            this.K[i2] = new ArrayList();
            this.G[i2] = new q[6];
            this.H[i2] = new q[6];
            this.J[i2] = 0;
            this.I[i2] = new q[6];
            for (int i3 = 0; i3 < 4; ++i3) {
                this.G[i2][i3] = new q();
                this.H[i2][i3] = new q();
                this.I[i2][i3] = new q();
            }
            FwHMI.M[i2] = new n(this, i2);
            FwHMI.an[i2] = new o(this, i2);
            this.am[i2] = new ArrayList();
            this.S[i2] = new int[]{25, 25};
            this.aj[i2] = new ArrayList[4];
            this.ak[i2] = new ArrayList[4];
        }
        this.b = this.k();
    }

    void a(int n2) {
        if (n2 <= 0) {
            return;
        }
        if (this.D == null) {
            this.D = new HMIApplication[n2 + 31 & 0xFFFFFFE0];
        } else if (this.D.length < n2) {
            HMIApplication[] hMIApplicationArray = new HMIApplication[n2 + 31 & 0xFFFFFFE0];
            System.arraycopy((Object)this.D, 0, (Object)hMIApplicationArray, 0, this.D.length);
            this.D = hMIApplicationArray;
        }
    }

    private void b(HMIApplication hMIApplication) {
        this.a(hMIApplication.getId() + 1);
        this.D[hMIApplication.getId()] = hMIApplication;
    }

    private void c(HMIApplication hMIApplication) {
        this.a(hMIApplication.getId() + 1);
        this.D[hMIApplication.getId()] = null;
    }

    private HMIApplication d(int n2) {
        int n3 = n2 / 10000;
        logHMIServiceMain.log(10000000, 2032087, (long)n3, (long)n2);
        if (this.D == null || n3 < 0 || this.D.length <= n3) {
            logHMIServiceHMI.log(100000, "WRN: HMIServiceImpl.getHMIApplication(id = %1): returning null", (long)n2);
            return null;
        }
        if (this.D[n3] == null) {
            logHMIServiceHMI.log(100000, 2033943, (long)n2);
        }
        return this.D[n3];
    }

    private HMIBundle[] b(String string) {
        if (string != null) {
            return (HMIBundle[])this.F.get(string);
        }
        return null;
    }

    private void a(String string, HMIBundle[] hMIBundleArray) {
        if (string != null) {
            this.F.put(string, hMIBundleArray);
            if (string.equals(this.a)) {
                this.E = hMIBundleArray;
            }
        }
    }

    void a(String string, int n2) {
        if (n2 <= 0 && string != null) {
            return;
        }
        HMIBundle[] hMIBundleArray = this.b(string);
        if (hMIBundleArray == null) {
            hMIBundleArray = new HMIBundle[n2 + 31 & 0xFFFFFFE0];
            this.a(string, hMIBundleArray);
        } else if (hMIBundleArray.length < n2) {
            HMIBundle[] hMIBundleArray2 = new HMIBundle[n2 + 31 & 0xFFFFFFE0];
            System.arraycopy((Object)hMIBundleArray, 0, (Object)hMIBundleArray2, 0, hMIBundleArray.length);
            hMIBundleArray = hMIBundleArray2;
            this.a(string, hMIBundleArray);
        }
    }

    private void a(String string, HMIBundle hMIBundle) {
        this.a(string, hMIBundle.getId() + 1);
        this.b((String)string)[hMIBundle.getId()] = hMIBundle;
        logHMIServiceMain.log(10000000, 2032088, (Object)hMIBundle, (Object)string, (long)hMIBundle.getId());
    }

    private void b(String string, HMIBundle hMIBundle) {
        this.a(string, hMIBundle.getId() + 1);
        this.b((String)string)[hMIBundle.getId()] = null;
        logHMIServiceMain.log(10000000, 2032089, (Object)hMIBundle, (Object)string, (long)hMIBundle.getId());
    }

    private HMIBundle e(int n2) {
        int n3 = n2 / 10000;
        logHMIServiceMain.log(10000000, 2032090, (long)n3, (long)n2);
        if (this.E == null) {
            this.E = this.b(this.a);
        }
        if (this.E == null) {
            logHMIServiceMain.log(10000000, 2032091);
            return null;
        }
        if (n3 < 0 || n3 >= this.E.length) {
            return null;
        }
        HMIBundle hMIBundle = this.E[n3];
        logHMIServiceMain.log(10000000, 2032092, (Object)hMIBundle);
        return hMIBundle;
    }

    private void e() {
        int n2 = this.y.length;
        for (int i2 = 0; i2 < n2; ++i2) {
            if (this.y[i2] == null) continue;
            HMITerminalRegistry.getTerminal(i2).setRootWindow(this.y[i2]);
        }
        this.z = true;
    }

    Screen a() {
        if (this.J[1] != 0 || Framework.isConsolidatedCombiVersion()) {
            return this.H[1][this.J[1]].f;
        }
        return null;
    }

    Screen[] b() {
        for (int i2 = 0; i2 < 4; ++i2) {
            this.ah[i2] = this.H[1][i2].f;
        }
        return this.ah;
    }

    public void setActiveSubterminal(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2033944, (long)n2, (long)n3);
        this.J[n2] = n3;
        if (n2 == 1 && System.getProperty("os.name").indexOf("Windows") >= 0 && Boolean.getBoolean("showcombi")) {
            CombiInfoEvent combiInfoEvent = new CombiInfoEvent(this.y[1], 0);
            combiInfoEvent.setType(4);
            combiInfoEvent.setActiveApplication(n3);
            EventQueue.getInstance().postEvent(combiInfoEvent);
        }
    }

    public void refreshTerminal(int n2) {
        logHMIServiceHMI.log(10000000, 2033945, (long)n2);
        if (EventQueue.isDispatchThread()) {
            this.f(n2);
        } else {
            try {
                EventQueue.invokeLater(new p(7, this, n2));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, "HMIServiceImpl.refreshTerminal(): Exception = %1", (Throwable)exception);
            }
        }
    }

    private void f(int n2) {
        logHMIServiceHMI.log(10000000, "HMIServiceImpl.refreshTerminalImpl( terminal = %1 ) called", (long)n2);
        for (int i2 = 0; i2 < 4; ++i2) {
            Screen screen;
            Screen screen2 = screen = this.H[1][i2] != null ? this.H[1][i2].f : null;
            if (screen == null) continue;
            logHMIServiceHMI.log(10000000, "HMIServiceImpl.refreshTerminalImpl( terminal = %1 ) reconnecting screen", (long)n2);
            screen.disconnecting();
            screen.connected(true, null);
            screen.paint();
        }
    }

    public Screen[] getPartialPopups(int n2) {
        logHMIServiceHMI.log(10000000, 2033947, (long)n2);
        HMIBundle hMIBundle = this.e(0);
        if (hMIBundle != null) {
            Screen[] screenArray = hMIBundle.getPartialPopups(n2);
            if (screenArray != null) {
                for (int i2 = 0; i2 < screenArray.length; ++i2) {
                    this.a(screenArray[i2], n2);
                }
            }
            logHMIServiceHMI.log(10000000, 2033948, (Object)screenArray);
            return screenArray;
        }
        logHMIServiceHMI.log(10000000, 2033949);
        return null;
    }

    public void showScreen(int n2, int n3, int n4, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        if (!this.z) {
            this.e();
        }
        logHMIServiceHMI.log(10000000, 2032093, (long)n2);
        logHMIServiceHMI.log(10000000, 2032094, (long)n4);
        logHMIServiceHMI.log(10000000, 2032095, bl);
        logHMIServiceHMI.log(10000000, 2032096, bl2);
        logHMIServiceHMI.log(10000000, 2032097, bl3);
        this.a(n2, n3, n4, bl, bl2, nArray, bl3, nArray2);
    }

    void a(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2033950, (long)n2, (long)n3);
        switch (this.T[n3]) {
            case 0: {
                logHMIServiceHMI.log(10000, 2032099);
                break;
            }
            case 1: {
                logHMIServiceHMI.log(10000000, 2033951);
                this.f();
                ((TghuEventQueue2)this.c).blockHardkeys();
                if (this.U[n3] == 2) {
                    logHMIServiceHMI.log(10000000, 2033952);
                    Screen screen = this.H[n3][0].f;
                    this.j(n3);
                    this.V[n3] = this.i(n3) ? 2 : 1;
                    IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                    int[] nArray = iAnimationController.getScreenChangeTypes(this.S[n3], screen, this.H[n3][0].f, this.S[n3][0], false);
                    if (this.S[n3][0] != nArray[0] || this.S[n3][1] != nArray[1]) {
                        logHMIServiceHMI.log(10000000, 2032100, (Object)this.S[0], (long)nArray[0]);
                        logHMIServiceHMI.log(10000000, 2032100, (Object)this.S[1], (long)nArray[1]);
                    }
                    this.S[n3][0] = nArray[0];
                    this.S[n3][1] = nArray[1];
                } else {
                    logHMIServiceHMI.log(10000000, 2033953);
                    if (this.i(n3)) {
                        logHMIServiceHMI.log(10000000, 2033954);
                        this.h(n3);
                        this.V[n3] = 2;
                    } else {
                        logHMIServiceHMI.log(10000000, 2033955);
                        if (this.I[n3][0].a != 0) {
                            if (this.H[n3][0].a == this.I[n3][0].a) {
                                IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                                int[] nArray = iAnimationController.getScreenChangeTypes(this.S[n3], this.H[n3][0].f, this.H[n3][0].f, this.S[n3][0], false);
                                this.S[n3][0] = nArray[0];
                                this.S[n3][1] = nArray[1];
                            }
                            this.b(n3, 0, this.I[n3][0].a, this.I[n3][0].b, true, this.I[n3][0].d, this.I[n3][0].e, this.I[n3][0].j);
                            this.I[n3][0].a = 0;
                        } else {
                            if (this.H[n3][0].a == this.G[n3][0].a) {
                                IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                                int[] nArray = iAnimationController.getScreenChangeTypes(this.S[n3], this.H[n3][0].f, this.G[n3][0].f, this.S[n3][0], false);
                                this.S[n3][0] = nArray[0];
                                this.S[n3][1] = nArray[1];
                            }
                            this.b(n3, 0, this.G[n3][0].a, true, true, this.G[n3][0].d, this.G[n3][0].e, this.G[n3][0].j);
                        }
                        this.V[n3] = 1;
                    }
                }
                this.T[n3] = 2;
                logHMIServiceHMI.log(10000000, 2033956);
                this.N[n3].startScreenChangeAnimation(this.S[n3][1], true);
                break;
            }
            case 2: {
                logHMIServiceHMI.log(10000000, 2033957);
                Screen screen = this.H[n3][0].f;
                int n4 = this.H[n3][0].a;
                HMIApplication hMIApplication = this.d(n4);
                if (this.V[n3] == 2) {
                    if (hMIApplication != null) {
                        if (this.H[n3][0].i) {
                            logHMIServiceHMI.log(10000000, 2032101, (long)this.H[n3][0].g);
                            hMIApplication.popupVisible(this.H[n3][0].g, n3);
                        } else {
                            logHMIServiceHMI.log(10000000, 2033958, (long)n4);
                            this.g(n3);
                        }
                    }
                } else if (this.U[n3] == 2 && hMIApplication != null) {
                    hMIApplication.screenVisible(n4, n3);
                }
                if (!this.i(n3)) {
                    if (this.V[n3] == 1) {
                        if (this.I[n3][0].a != 0) {
                            if (this.I[n3][0].a == this.H[n3][0].a) {
                                this.H[n3][0].f.setLocked(this.I[n3][0].e);
                                this.H[n3][0].f.hideNotScreenChangeSurvivingPopups();
                                int[] nArray = this.I[n3][0].j;
                                if (nArray != null && nArray.length > 0) {
                                    this.H[n3][0].f.showPartialPopups(nArray);
                                } else {
                                    IRootWindow iRootWindow = this.y[n3];
                                    iRootWindow.repaint();
                                }
                                this.I[n3][0].a = 0;
                                this.T[n3] = 0;
                                HMITerminalRegistry.getTerminal(n3).getIAnimationController().releaseAnimation(this.N[n3]);
                                logHMIServiceHMI.log(10000000, 2033959);
                                ((TghuEventQueue2)this.c).unBlockHardkeys();
                                ((TghuEventQueue2)this.c).unBlockScreenChangeDisturbingEvents();
                                break;
                            }
                            this.U[n3] = 1;
                            this.T[n3] = 1;
                            Screen screen2 = this.d(this.I[n3][0].a, n3);
                            IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                            int[] nArray = this.I[n3][0].c ? P : O;
                            int[] nArray2 = iAnimationController.getScreenChangeTypes(nArray, screen, screen2, 25, this.I[n3][0].b);
                            this.S[n3][0] = nArray2[0];
                            this.S[n3][1] = nArray2[1];
                            logHMIServiceHMI.log(10000000, 2033956);
                            this.N[n3].startScreenChangeAnimation(nArray2[0], false);
                            break;
                        }
                        this.T[n3] = 0;
                        HMITerminalRegistry.getTerminal(n3).getIAnimationController().releaseAnimation(this.N[n3]);
                        ((TghuEventQueue2)this.c).unBlockHardkeys();
                        ((TghuEventQueue2)this.c).unBlockScreenChangeDisturbingEvents();
                        break;
                    }
                    this.U[n3] = 2;
                    this.T[n3] = 1;
                    if (this.I[n3][0].a != 0) {
                        Screen screen3 = this.d(this.I[n3][0].a, n3);
                        IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                        int[] nArray = new int[]{20, 20};
                        int[] nArray3 = iAnimationController.getScreenChangeTypes(nArray, screen, screen3, 25, false);
                        this.S[n3][0] = nArray3[0];
                        this.S[n3][1] = nArray3[1];
                        logHMIServiceHMI.log(10000000, 2033956);
                        this.N[n3].startScreenChangeAnimation(nArray3[0], false);
                        break;
                    }
                    Screen screen4 = this.G[n3][0].f;
                    IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                    int[] nArray = new int[]{20, 20};
                    int[] nArray4 = iAnimationController.getScreenChangeTypes(nArray, screen, screen4, 25, false);
                    this.S[n3][0] = nArray4[0];
                    this.S[n3][1] = nArray4[1];
                    logHMIServiceHMI.log(10000000, 2033956);
                    this.N[n3].startScreenChangeAnimation(nArray4[0], false);
                    break;
                }
                if (this.H[n3][0].f == ((q)this.K[n3].get((int)0)).f) {
                    this.T[n3] = 0;
                    HMITerminalRegistry.getTerminal(n3).getIAnimationController().releaseAnimation(this.N[n3]);
                    ((TghuEventQueue2)this.c).unBlockHardkeys();
                    ((TghuEventQueue2)this.c).unBlockScreenChangeDisturbingEvents();
                    break;
                }
                this.U[n3] = 2;
                this.T[n3] = 1;
                Screen screen5 = ((q)this.K[n3].get((int)0)).f;
                IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n3).getIAnimationController();
                int[] nArray = new int[]{20, 20};
                int[] nArray5 = iAnimationController.getScreenChangeTypes(nArray, screen, screen5, 25, false);
                this.S[n3][0] = nArray5[0];
                this.S[n3][1] = nArray5[1];
                logHMIServiceHMI.log(10000000, 2033956);
                this.N[n3].startScreenChangeAnimation(nArray5[0], false);
                break;
            }
            default: {
                logHMIServiceHMI.log(10000, 2033960);
            }
        }
        logHMIServiceHMI.log(10000000, 2032103);
    }

    private void g(int n2) {
        int n3 = this.H[n2][0].a;
        logHMIServiceHMI.log(10000000, 2033961, (long)n3);
        q q2 = this.f(n3, n2);
        if (q2 != null) {
            logHMIServiceHMI.log(10000000, 2033962, (long)q2.a);
            if (this.H[n2][0].f == q2.f) {
                q2.i = true;
            } else {
                logHMIServiceHMI.log(10000000, 2033963);
            }
        }
        this.H[n2][0].i = true;
    }

    private void a(int n2, int n3, int n4, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        if (FwHMI.c(n2)) {
            logHMIServiceHMI.log(10000000, 2033964);
            this.I[n2][n3].a(n4, bl, bl2, nArray, bl3, nArray2);
            return;
        }
        switch (this.T[n2]) {
            case 0: {
                logHMIServiceHMI.log(10000000, 2032104);
                IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                int[] nArray3 = iAnimationController.getScreenChangeTypes(bl2 ? P : O, this.H[n2][n3].f, this.d(n4, n2), 25, bl);
                if (nArray3[0] != 25 || nArray3[1] != 25) {
                    this.N[n2] = iAnimationController.getIAnimation();
                    this.N[n2].addListener(M[n2]);
                    ((TghuEventQueue2)this.c).blockScreenChangeDisturbingEvents();
                    this.T[n2] = 1;
                    this.I[n2][n3].a(n4, bl, bl2, nArray, bl3, nArray2);
                    this.U[n2] = this.b(this.H[n2][n3].f, n2) ? 2 : 1;
                    this.S[n2][0] = nArray3[0];
                    this.S[n2][1] = nArray3[1];
                    logHMIServiceHMI.log(10000000, 2033965);
                    this.N[n2].startScreenChangeAnimation(nArray3[0], false);
                    break;
                }
                this.b(n2, n3, n4, bl, false, nArray, bl3, nArray2);
                break;
            }
            case 1: {
                logHMIServiceHMI.log(10000000, 2032105);
                this.I[n2][n3].a(n4, bl, bl2, nArray, bl3, nArray2);
                IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                int[] nArray4 = iAnimationController.getScreenChangeTypes(bl2 ? P : O, this.H[n2][n3].f, this.d(n4, n2), this.S[n2][0], bl);
                logHMIServiceHMI.log(10000000, 2032106, (Object)this.S[0], (long)nArray4[0]);
                logHMIServiceHMI.log(10000000, 2032107, (Object)this.S[1], (long)nArray4[1]);
                this.S[n2][0] = nArray4[0];
                this.S[n2][1] = nArray4[1];
                this.N[n2].setScreenChangeType(nArray4[0]);
                break;
            }
            case 2: {
                logHMIServiceHMI.log(10000000, 2032108);
                this.I[n2][n3].a(n4, bl, bl2, nArray, bl3, nArray2);
            }
        }
    }

    private Screen d(int n2, int n3) {
        HMITerminal hMITerminal = HMITerminalRegistry.getTerminal(n3);
        ScreenCache screenCache = null;
        Screen screen = null;
        if (hMITerminal != null) {
            screenCache = hMITerminal.getScreenCache();
        }
        if (screenCache != null) {
            screen = screenCache.getScreen(n2);
        }
        if (screen != null) {
            return screen;
        }
        if (n2 == AndroidAutoLink.SCREEN_ID) {
            screen = new AndroidAutoScreen(n2);
            if (hMITerminal != null) {
                screen.setTerminal(hMITerminal);
            }
            if (screenCache != null) {
                screenCache.putScreen(screen);
            }
            return screen;
        }
        HMIBundle hMIBundle = this.e(n2);
        if (hMIBundle != null) {
            logHMIServiceMain.log(10000000, 2032109, (Object)hMIBundle);
            long l2 = System.currentTimeMillis();
            screen = hMIBundle.getScreen(n2, n3);
            x.log(10000000, 2033966, System.currentTimeMillis() - l2);
            if (n2 == AndroidAutoMenuPatch.MAIN_MENU_SCREEN && screen != null) {
                try {
                    int patched = AndroidAutoMenuPatch.patch(screen, AndroidAutoLink.EV_MENU);
                    AndroidAutoLink.log("main menu: " + patched + " Audi connect tile(s) -> Android Auto");
                } catch (Throwable t) {
                    AndroidAutoLink.log("main menu patch failed: " + t);
                }
            }
            if (screen != null && screenCache != null) {
                logHMIServiceMain.log(10000000, 2032110, (Object)screen);
                screen.setTerminal(hMITerminal);
                screenCache.putScreen(screen);
                return screen;
            }
        }
        logHMIServiceMain.log(10000000, 2032111, (long)n2);
        return null;
    }

    private void b(int n2, int n3, int n4, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        this.logTimestamp("FwHMI.changeToScreen() entered.");
        logHMIServiceHMI.log(10000000, 0x1F01F0, (long)n4, (long)(bl ? 1 : 0));
        if (LogManager.logDebug) {
            System.out.println("LOG: show screen, ID = " + n4);
        }
        Screen screen = this.G[n2][n3].f;
        IRootWindow iRootWindow = this.y[n2];
        if (screen != null && screen.getID() == n4) {
            this.G[n2][n3].j = nArray2;
            if (bl && n4 == this.H[n2][n3].a) {
                logHMIServiceHMI.log(10000000, 0x1F01F1);
                screen.disconnecting();
                screen.connected(bl, nArray2);
                if (bl3) {
                    screen.setLocked(bl3);
                }
                iRootWindow.repaint();
            } else {
                logHMIServiceHMI.log(10000000, 2032114);
                screen.hideNotScreenChangeSurvivingPopups();
                if (nArray2 != null && nArray2.length > 0) {
                    screen.showPartialPopups(nArray2);
                } else {
                    iRootWindow.repaint();
                }
            }
            logHMIServiceHMI.log(10000000, 2032115, (long)n4);
            return;
        }
        HMIBundle hMIBundle = this.e(n4);
        this.logTimestamp("FwHMI.showScreen() getHMIBundle finished");
        if (hMIBundle != null) {
            logHMIServiceHMI.log(10000000, 2032116, (Object)hMIBundle);
            Screen screen2 = this.d(n4, n2);
            this.logTimestamp("FwHMI.showScreen() got screen.");
            if (screen2 != null) {
                logHMIServiceHMI.log(10000000, 2032117, (Object)screen2);
                screen2.setTerminal(HMITerminalRegistry.getTerminal(n2));
                screen2.setState(nArray);
                if (!FwHMI.c(n2)) {
                    if (screen != null) {
                        iRootWindow.remove(screen);
                        this.a(n2, n3, screen);
                    }
                    this.a(n2, n3, screen2, bl, nArray2);
                    if (bl3) {
                        screen2.setLocked(bl3);
                    }
                    iRootWindow.add(screen2);
                    if (!bl2) {
                        iRootWindow.repaint();
                    }
                }
                this.G[n2][n3].a(n4, bl, bl2, nArray, bl3, screen2, nArray2);
            } else {
                logHMIServiceHMI.log(10000000, 2032118, (long)n4);
            }
        } else {
            logHMIServiceHMI.log(10000000, 2032119, (long)n4);
        }
        if (this.ae != null) {
            try {
                this.ae.mMIPanel_LogEntry("" + this.G[n2][n3].a);
            }
            catch (DSINonFatalException dSINonFatalException) {
                logHMIServiceMain.log(10000000, 2032120, (Throwable)dSINonFatalException);
            }
            catch (DSIFatalException dSIFatalException) {
                logHMIServiceMain.log(10000000, 2032121, (Throwable)dSIFatalException);
                this.ae = null;
            }
        }
        logHMIServiceHMI.log(10000000, 2032115, (long)n4);
        this.logTimestamp("FwHMI.changeScreen() finished.");
    }

    private void a(int n2, int n3, Screen screen, boolean bl, int[] nArray) {
        logHMIServiceMain.log(10000000, 2032122, (Object)screen, (long)screen.getID(), (long)(bl ? 1 : 0));
        try {
            int[] nArray2;
            HMIModel modelObj;
            int[] condIds;
            if (n2 == 1 && screen.getEventProcessing() == 1) {
                if (bl) {
                    screen.disconnecting();
                    screen.connected(bl, nArray);
                }
                return;
            }
            this.b(n2, n3);
            this.c(n2, n3);
            HMIView[] hMIViewArray = screen.getViews();
            if (hMIViewArray != null) {
                for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
                    if (hMIViewArray[i2] == null) continue;
                    modelObj = this.getModel(n2, hMIViewArray[i2].getModelID());
                    if (modelObj != null) {
                        logHMIServiceMain.log(10000000, 2032123, (Object)hMIViewArray[i2]);
                        logHMIServiceMain.log(10000000, 2032124, (Object)modelObj);
                        hMIViewArray[i2].setModel((HMIModelGUI)modelObj);
                        modelObj.addReference();
                        continue;
                    }
                    this.a(n2, n3, hMIViewArray[i2]);
                }
            }
            if ((condIds = screen.getConditionIDs()) != null) {
                for (int i3 = 0; i3 < condIds.length; ++i3) {
                    if (condIds[i3] == 0 || condIds[i3] == -1) continue;
                    HMIModel hMIModel = this.getModel(n2, condIds[i3]);
                    if (hMIModel != null) {
                        logHMIServiceMain.log(10000000, 2032125, (long)condIds[i3]);
                        logHMIServiceMain.log(10000000, 2032126, (Object)hMIModel);
                        hMIModel.addReference();
                        continue;
                    }
                    this.a(n2, n3, condIds[i3]);
                }
            }
            if ((nArray2 = screen.getReplacementIDs()) != null) {
                for (int i4 = 0; i4 < nArray2.length; ++i4) {
                    if (nArray2[i4] == 0) continue;
                    HMIModel hMIModel = this.getModel(n2, nArray2[i4]);
                    if (hMIModel != null) {
                        logHMIServiceMain.log(10000000, 0x1F01FF, (long)nArray2[i4]);
                        logHMIServiceMain.log(10000000, 2032128, (Object)hMIModel);
                        hMIModel.addReference();
                        continue;
                    }
                    this.a(n2, n3, nArray2[i4]);
                }
            }
            screen.connected(bl, nArray);
            this.H[n2][n3].f = screen;
            this.H[n2][n3].a = screen.getID();
        }
        catch (Exception exception) {
            logHMIServiceMain.log(10000000, 2032129, (Throwable)exception);
        }
        logHMIServiceMain.log(10000000, 2032130, (Object)screen);
    }

    private void a(Screen screen, int n2) {
        logHMIServiceMain.log(10000000, 2033967, (Object)screen, (long)screen.getID());
        try {
            int[] nArray;
            HMIModel modelObj;
            int[] condIds;
            HMIView[] hMIViewArray = screen.getViews();
            if (hMIViewArray != null) {
                for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
                    if (hMIViewArray[i2] == null || (modelObj = this.getModel(n2, hMIViewArray[i2].getModelID())) == null) continue;
                    logHMIServiceMain.log(10000000, 2033968, (Object)hMIViewArray[i2]);
                    logHMIServiceMain.log(10000000, 2033969, (Object)modelObj);
                    hMIViewArray[i2].setModel((HMIModelGUI)modelObj);
                    modelObj.addReference();
                }
            }
            if ((condIds = screen.getConditionIDs()) != null) {
                for (int i3 = 0; i3 < condIds.length; ++i3) {
                    HMIModel hMIModel;
                    if (condIds[i3] == 0 || condIds[i3] == -1 || (hMIModel = this.getModel(n2, condIds[i3])) == null) continue;
                    logHMIServiceMain.log(10000000, 2033970, (long)condIds[i3]);
                    logHMIServiceMain.log(10000000, 2033971, (Object)hMIModel);
                    hMIModel.addReference();
                }
            }
            if ((nArray = screen.getReplacementIDs()) != null) {
                for (int i4 = 0; i4 < nArray.length; ++i4) {
                    HMIModel hMIModel;
                    if (nArray[i4] == 0 || (hMIModel = this.getModel(n2, nArray[i4])) == null) continue;
                    logHMIServiceMain.log(10000000, 2033972, (long)nArray[i4]);
                    logHMIServiceMain.log(10000000, 2033973, (Object)hMIModel);
                    hMIModel.addReference();
                }
            }
        }
        catch (Exception exception) {
            logHMIServiceMain.log(10000000, 2033974, (Throwable)exception);
        }
        logHMIServiceMain.log(10000000, 2033975, (Object)screen);
    }

    void b(int n2, int n3) {
        Object object = this.ai;
        synchronized (object) {
            if (n2 < 0 || n2 >= 6) {
                return;
            }
            if (this.aj[n2][n3] == null) {
                return;
            }
            this.aj[n2][n3].clear();
        }
    }

    void c(int n2, int n3) {
        Object object = this.ai;
        synchronized (object) {
            if (n2 < 0 || n2 >= 6) {
                return;
            }
            if (this.ak[n2][n3] == null) {
                return;
            }
            this.ak[n2][n3].clear();
        }
    }

    void a(int n2, int n3, HMIView hMIView) {
        Object object = this.ai;
        synchronized (object) {
            logHMIServiceMain.log(10000000, 2032131, (Object)hMIView);
            if (n2 < 0 || n2 >= 6) {
                return;
            }
            if (this.aj[n2][n3] == null) {
                this.aj[n2][n3] = new ArrayList();
            }
            this.aj[n2][n3].add(hMIView);
        }
    }

    void a(int n2, int n3, int n4) {
        Object object = this.ai;
        synchronized (object) {
            logHMIServiceMain.log(10000000, 2032132, (long)n4);
            if (n2 < 0 || n2 >= 6) {
                return;
            }
            if (this.ak[n2][n3] == null) {
                this.ak[n2][n3] = new ArrayList();
            }
            this.ak[n2][n3].add(new Integer(n4));
        }
    }

    void a(HMIApplication hMIApplication) {
        Object object = this.ai;
        synchronized (object) {
            int n2;
            int n3;
            int n4;
            int n5;
            int n6 = hMIApplication.getId();
            for (n5 = 0; n5 < this.aj.length; ++n5) {
                for (n4 = 0; n4 < 4; ++n4) {
                    if (this.aj[n5] == null || this.aj[n5][n4] == null) continue;
                    n3 = this.aj[n5][n4].size();
                    for (n2 = 0; n2 < n3; ++n2) {
                        HMIModel hMIModel;
                        HMIView hMIView = (HMIView)this.aj[n5][n4].get(n2);
                        int n7 = hMIView.getModelID();
                        if (n7 / 10000 != n6 || (hMIModel = hMIApplication.getModel(n7)) == null) continue;
                        logHMIServiceMain.log(10000000, 2032133, (Object)hMIView);
                        logHMIServiceMain.log(10000000, 2032134, (Object)hMIModel);
                        hMIView.setModel(hMIModel);
                        hMIModel.addReference();
                        hMIModel.deferredConnected();
                        this.aj[n5][n4].remove(n2);
                        --n3;
                        --n2;
                    }
                }
            }
            for (n5 = 0; n5 < this.ak.length; ++n5) {
                for (n4 = 0; n4 < 4; ++n4) {
                    if (this.ak[n5] == null || this.ak[n5][n4] == null) continue;
                    n3 = this.ak[n5][n4].size();
                    for (n2 = 0; n2 < n3; ++n2) {
                        HMIModel hMIModel;
                        int n8 = ((Integer)this.ak[n5][n4].get(n2)).intValue();
                        if (n8 / 10000 != n6 || (hMIModel = hMIApplication.getModel(n8)) == null) continue;
                        logHMIServiceMain.log(10000000, 2032135, (long)n8);
                        logHMIServiceMain.log(10000000, 2032136, (Object)hMIModel);
                        hMIModel.addReference();
                        hMIModel.deferredConnected();
                        this.ak[n5][n4].remove(n2);
                        --n3;
                        --n2;
                    }
                }
            }
        }
    }

    private void a(int n2, int n3, Screen screen) {
        logHMIServiceMain.log(10000000, 2032137, (Object)screen, (long)screen.getID());
        if (n2 == 1 && screen.getEventProcessing() == 1) {
            return;
        }
        try {
            int[] nArray;
            HMIModel modelObj;
            int[] condIds;
            screen.disconnecting();
            HMIView[] hMIViewArray = screen.getViews();
            if (hMIViewArray != null) {
                for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
                    if (hMIViewArray[i2] == null || (modelObj = this.getModel(n2, hMIViewArray[i2].getModelID())) == null) continue;
                    logHMIServiceMain.log(10000000, 2032138, (Object)hMIViewArray[i2]);
                    logHMIServiceMain.log(10000000, 2032139, (Object)modelObj);
                    hMIViewArray[i2].setModel(null);
                    modelObj.removeReference();
                }
            }
            if ((condIds = screen.getConditionIDs()) != null) {
                for (int i3 = 0; i3 < condIds.length; ++i3) {
                    HMIModel hMIModel;
                    if (condIds[i3] == 0 || condIds[i3] == -1 || (hMIModel = this.getModel(n2, condIds[i3])) == null) continue;
                    logHMIServiceMain.log(10000000, 2032140, (long)condIds[i3]);
                    logHMIServiceMain.log(10000000, 2032141, (Object)hMIModel);
                    hMIModel.removeReference();
                }
            }
            if ((nArray = screen.getReplacementIDs()) != null) {
                for (int i4 = 0; i4 < nArray.length; ++i4) {
                    HMIModel hMIModel;
                    if (nArray[i4] == 0 || (hMIModel = this.getModel(n2, nArray[i4])) == null) continue;
                    logHMIServiceMain.log(10000000, 2032142, (long)nArray[i4]);
                    logHMIServiceMain.log(10000000, 2032143, (Object)hMIModel);
                    hMIModel.removeReference();
                }
            }
            this.H[n2][n3].f = null;
            this.H[n2][n3].a = 0;
        }
        catch (Exception exception) {
            logHMIServiceMain.log(10000000, 2032144, (Throwable)exception);
        }
        logHMIServiceMain.log(10000000, 2032145, (Object)screen);
    }

    public void showPopupScreen(int n2, int n3, int n4, int n5, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        logHMIServiceHMI.log(10000000, 2033976, (long)n2, (long)n3, (long)n4);
        logHMIServiceHMI.log(10000000, 2033977, (long)n5);
        if (!this.z) {
            this.e();
        }
        this.showPopupScreenImpl(n2, n3, n4, n5, bl, bl2, nArray, bl3, nArray2);
    }

    public void removePopupScreen(int n2, int n3, int n4, boolean bl) {
        logHMIServiceHMI.log(10000000, 2032148, (long)n2, (long)n3);
        this.a(n2, n3, bl, true);
    }

    public void replacePopupScreen(int n2, int n3, int n4, int n5, int n6, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        logHMIServiceHMI.log(10000000, 2032149, (long)n2, (long)n3, (long)n4);
        logHMIServiceHMI.log(10000000, 2032150, (long)n5, (long)n6);
        if (n3 == n5) {
            if (bl && n3 == this.H[n2][0].a) {
                IRootWindow iRootWindow = this.y[n2];
                Screen screen = this.H[n2][0].f;
                logHMIServiceHMI.log(10000000, 2032151);
                screen.disconnecting();
                screen.connected(bl, nArray2);
                if (bl3) {
                    screen.setLocked(bl3);
                }
                iRootWindow.repaint();
            } else {
                logHMIServiceHMI.log(10000000, 2032152);
            }
            return;
        }
        Screen screen = this.d(n5, n2);
        if (screen != null) {
            logHMIServiceHMI.log(10000000, 2032153, (Object)screen);
            HMITerminal hMITerminal = HMITerminalRegistry.getTerminal(n2);
            screen.setTerminal(hMITerminal);
            screen.setState(nArray);
            this.a(screen, n2, n4, n6, bl, bl2, nArray, bl3, false, nArray2);
            this.a(n2, n3, bl2, false);
        } else {
            logHMIServiceHMI.log(10000000, 2032154, (long)n5);
        }
        logHMIServiceHMI.log(10000000, 2032155);
    }

    private void h(int n2) {
        logHMIServiceHMI.log(10000000, 2033978);
        Screen screen = this.G[n2][0].f;
        int n3 = this.G[n2][0].a;
        IRootWindow iRootWindow = this.y[n2];
        if (screen != null) {
            iRootWindow.remove(screen);
            this.a(n2, 0, screen);
            HMIApplication hMIApplication = this.d(n3);
            if (hMIApplication != null) {
                hMIApplication.screenHidden(n3, n2);
            }
        }
        Screen screen2 = ((q)this.K[n2].get((int)0)).f;
        this.a(n2, 0, screen2, ((q)this.K[n2].get((int)0)).b, ((q)this.K[n2].get((int)0)).j);
        if (((q)this.K[n2].get((int)0)).e) {
            screen2.setLocked(true);
        }
        this.H[n2][0].g = ((q)this.K[n2].get((int)0)).g;
        iRootWindow.add(screen2);
        if (n2 == 1) {
            iRootWindow.repaint();
        }
        logHMIServiceHMI.log(10000000, 2033979);
    }

    private void e(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2032157, (long)n2);
        Framework.getSMInterpreter().startPopup(n3, n2);
    }

    public void showPopupScreenImpl(int n2, int n3, int n4, int n5, boolean bl, boolean bl2, int[] nArray, boolean bl3, int[] nArray2) {
        logHMIServiceHMI.log(10000000, 2033980, (long)n2, (long)n3, (long)n4);
        HMIBundle hMIBundle = this.e(n3);
        if (hMIBundle != null) {
            logHMIServiceHMI.log(10000000, 2032159, (Object)hMIBundle);
            Screen screen = hMIBundle.getScreen(n3, n2);
            logHMIServiceHMI.log(10000000, 2032160, (long)n5);
            if (screen != null) {
                logHMIServiceHMI.log(10000000, 2032161, (Object)screen);
                HMITerminal hMITerminal = HMITerminalRegistry.getTerminal(n2);
                screen.setTerminal(hMITerminal);
                this.a(screen, n2, n4, n5, bl, bl2, nArray, bl3, true, nArray2);
                if (this.c(screen, n2)) {
                    switch (this.T[n2]) {
                        case 0: {
                            Screen screen2 = ((q)this.K[n2].get((int)0)).f;
                            IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                            int[] nArray3 = iAnimationController.getScreenChangeTypes(bl2 ? Q : O, this.H[n2][0].f, screen2, 25, false);
                            logHMIServiceHMI.log(10000000, 2032162);
                            this.N[n2] = hMITerminal.getIAnimationController().getIAnimation();
                            this.N[n2].addListener(M[n2]);
                            ((TghuEventQueue2)this.c).blockScreenChangeDisturbingEvents();
                            this.T[n2] = 1;
                            this.U[n2] = this.b(this.H[n2][0].f, n2) ? 2 : 1;
                            if (this.H[n2][0].f != null) {
                                this.S[n2][0] = nArray3[0];
                                this.S[n2][1] = nArray3[1];
                                logHMIServiceHMI.log(10000000, 2033981);
                                this.N[n2].startScreenChangeAnimation(nArray3[0], false);
                                break;
                            }
                            M[n2].animationFinished(7);
                            break;
                        }
                        case 1: {
                            logHMIServiceHMI.log(10000000, 2032163);
                            IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                            int[] nArray4 = iAnimationController.getScreenChangeTypes(bl2 ? Q : O, this.H[n2][0].f, this.d(n3, n2), this.S[n2][0], false);
                            logHMIServiceHMI.log(10000000, 2032164, (long)nArray4[0]);
                            this.S[n2][0] = nArray4[0];
                            this.S[n2][1] = nArray4[1];
                            this.N[n2].setScreenChangeType(nArray4[0]);
                            break;
                        }
                        case 2: {
                            logHMIServiceHMI.log(10000000, 2032165);
                            logHMIServiceHMI.log(10000000, 2032166, (Object)screen);
                            break;
                        }
                    }
                } else {
                    logHMIServiceHMI.log(10000000, 2032167);
                    HMIApplication hMIApplication = this.d(n3);
                    if (hMIApplication != null) {
                        logHMIServiceHMI.log(10000000, 2032168, (long)n4);
                        hMIApplication.popupHidden(n4, n2);
                    }
                }
            } else {
                logHMIServiceHMI.log(10000000, 2032169, (long)n3);
            }
        } else {
            logHMIServiceHMI.log(10000000, 2032170, (long)n3);
        }
        logHMIServiceHMI.log(10000000, 2032171, (long)n3);
    }

    public void showPopup(int n2) {
        this.showPopup(n2, Framework.isFrontMainUnit() ? 0 : -1);
    }

    public void showPopup(int n2, int n3) {
        this.showPopup(n2, n3, false);
    }

    public void showPopup(int n2, boolean bl) {
        this.showPopup(n2, Framework.isFrontMainUnit() ? 0 : -1, bl);
    }

    public void showPopup(int n2, int n3, boolean bl) {
        logHMIServiceHMI.log(10000000, 2033982, (long)n2, (long)n3);
        if (n3 == -1) {
            for (int i2 = 0; i2 < this.y.length; ++i2) {
                IRootWindow iRootWindow = this.y[i2];
                if (iRootWindow == null) continue;
                this.showPopup(n2, i2, bl);
            }
        } else {
            if (this.L[n3] && n2 / 10000 != 17) {
                logHMIServiceHMI.log(10000000, 2033983, (long)n2, (long)n3);
                return;
            }
            try {
                if (bl) {
                    if (EventQueue.isDispatchThread()) {
                        this.e(n2, n3);
                    }
                    EventQueue.invokeAndWait(new p(1, this, 0, n3, n2));
                }
                EventQueue.invokeLater(new p(1, this, 0, n3, n2));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032175, (Throwable)exception);
            }
        }
        logHMIServiceHMI.log(10000000, 2033984, (long)n2, (long)n3);
    }

    private void a(Screen screen, int n2, int n3, int n4, boolean bl, boolean bl2, int[] nArray, boolean bl3, boolean bl4, int[] nArray2) {
        int n5;
        if (screen == null) {
            return;
        }
        if (this.K[n2].size() > 0) {
            int n6 = screen.getID();
            for (n5 = 0; n5 < this.K[n2].size(); ++n5) {
                if (n6 != ((q)this.K[n2].get((int)n5)).f.getID()) continue;
                return;
            }
        }
        for (n5 = 0; n5 < this.K[n2].size() && ((q)this.K[n2].get((int)n5)).h > n4; ++n5) {
        }
        q q2 = new q();
        q2.a(screen.getID(), bl, bl2, nArray, bl3, screen, nArray2);
        q2.g = n3;
        q2.i = bl4;
        q2.h = n4;
        this.K[n2].add(n5, q2);
    }

    private q f(int n2, int n3) {
        int n4;
        if (this.K == null) {
            return null;
        }
        for (n4 = 0; n4 < this.K[n3].size() && ((q)this.K[n3].get((int)n4)).f.getID() != n2; ++n4) {
        }
        if (n4 < this.K[n3].size()) {
            return (q)this.K[n3].get(n4);
        }
        return null;
    }

    private boolean b(Screen screen, int n2) {
        if (this.K == null) {
            return false;
        }
        for (int i2 = 0; i2 < this.K[n2].size(); ++i2) {
            if (((q)this.K[n2].get((int)i2)).f != screen) continue;
            return true;
        }
        return false;
    }

    private boolean g(int n2, int n3) {
        if (this.K == null) {
            return false;
        }
        for (int i2 = 0; i2 < this.K[n3].size(); ++i2) {
            if (((q)this.K[n3].get((int)i2)).g != n2) continue;
            return true;
        }
        return false;
    }

    private boolean c(Screen screen, int n2) {
        return ((q)this.K[n2].get((int)0)).f == screen;
    }

    static boolean b(int n2) {
        if (FwHMI.getHMIServiceImpl().K[n2].size() > 0) {
            FwHMI.getHMIServiceImpl().removePopup(((q)FwHMI.getHMIServiceImpl().K[n2].get((int)0)).g, n2, true);
            return true;
        }
        return false;
    }

    static boolean c(int n2) {
        return FwHMI.getHMIServiceImpl().K[n2].size() > 0;
    }

    public int getCurrentPopup() {
        return this.getCurrentPopup(0);
    }

    public int getCurrentPopup(int n2) {
        if (this.i(n2)) {
            return ((q)this.K[n2].get((int)0)).g;
        }
        return -1;
    }

    private boolean i(int n2) {
        return this.K[n2] != null && this.K[n2].size() > 0;
    }

    private void h(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2032179, (long)n2);
        Framework.getSMInterpreter().stopPopup(n3, n2);
    }

    private void a(int n2, int n3, boolean bl, boolean bl2) {
        logHMIServiceHMI.log(10000000, 2032180, (long)n3, (long)(n3 / 10000));
        logHMIServiceHMI.log(10000000, 2032181, bl, (long)n3);
        q q2 = this.f(n3, n2);
        if (q2 != null) {
            logHMIServiceHMI.log(10000000, 2032182, (long)q2.a);
            if (this.H[n2][0].f == q2.f) {
                logHMIServiceHMI.log(10000000, 2032183);
                this.H[n2][0].i = bl2;
                switch (this.T[n2]) {
                    case 0: {
                        logHMIServiceHMI.log(10000000, 2032184);
                        this.N[n2] = HMITerminalRegistry.getTerminal(n2).getIAnimationController().getIAnimation();
                        this.N[n2].addListener(M[n2]);
                        ((TghuEventQueue2)this.c).blockScreenChangeDisturbingEvents();
                        this.K[n2].remove(q2);
                        this.U[n2] = 2;
                        this.T[n2] = 1;
                        Screen screen = this.i(n2) ? ((q)this.K[n2].get((int)0)).f : (this.I[n2][0].a != 0 ? this.d(this.I[n2][0].a, n2) : this.G[n2][0].f);
                        if (screen == null) {
                            logHMIServiceHMI.log(10000000, 2032185);
                        } else {
                            logHMIServiceHMI.log(10000000, 2032186, (long)screen.getID());
                        }
                        IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                        int[] nArray = iAnimationController.getScreenChangeTypes(bl ? R : O, this.H[n2][0].f, screen, 25, false);
                        logHMIServiceHMI.log(10000000, 2032187, (long)nArray[0], (long)nArray[1]);
                        this.S[n2][0] = nArray[0];
                        this.S[n2][1] = nArray[1];
                        logHMIServiceHMI.log(10000000, 2033985);
                        this.N[n2].startScreenChangeAnimation(nArray[0], false);
                        break;
                    }
                    case 1: {
                        logHMIServiceHMI.log(10000000, 2032188);
                        this.K[n2].remove(q2);
                        Screen screen = this.i(n2) ? ((q)this.K[n2].get((int)0)).f : (this.I[n2][0].a != 0 ? this.d(this.I[n2][0].a, n2) : this.G[n2][0].f);
                        IAnimationController iAnimationController = HMITerminalRegistry.getTerminal(n2).getIAnimationController();
                        int[] nArray = iAnimationController.getScreenChangeTypes(bl ? R : O, this.H[n2][0].f, screen, this.S[n2][0], false);
                        logHMIServiceHMI.log(10000000, 2032189, (long)nArray[0]);
                        this.S[n2][0] = nArray[0];
                        this.S[n2][1] = nArray[1];
                        this.N[n2].setScreenChangeType(nArray[0]);
                        break;
                    }
                    case 2: {
                        logHMIServiceHMI.log(10000000, 2032190);
                        this.K[n2].remove(q2);
                        break;
                    }
                }
            } else {
                logHMIServiceHMI.log(10000000, 2032191);
                this.K[n2].remove(q2);
                if (!this.g(q2.g, n2)) {
                    HMIApplication hMIApplication = this.d(n3);
                    if (hMIApplication != null) {
                        logHMIServiceHMI.log(10000000, 2032192, (long)q2.g);
                        hMIApplication.popupRemoved(q2.g, n2);
                    }
                } else {
                    logHMIServiceHMI.log(10000000, 2032193);
                }
            }
        } else {
            logHMIServiceHMI.log(10000000, 2032194, (long)n3);
        }
        logHMIServiceHMI.log(10000000, 2032195, (long)n3);
    }

    private void j(int n2) {
        logHMIServiceHMI.log(10000000, 2032196, (long)n2);
        Screen screen = this.H[n2][0].f;
        logHMIServiceHMI.log(10000000, 2032197, (Object)screen);
        if (screen != null) {
            HMIApplication hMIApplication;
            IRootWindow iRootWindow = this.y[n2];
            int n3 = screen.getID();
            int n4 = this.H[n2][0].g;
            logHMIServiceHMI.log(10000000, 2032198, (long)n3);
            logHMIServiceHMI.log(10000000, 2032199, (long)n4);
            iRootWindow.remove(screen);
            this.a(n2, 0, screen);
            if (this.H[n2][0].i) {
                if (!this.g(n4, n2)) {
                    hMIApplication = this.d(n3);
                    if (hMIApplication != null) {
                        logHMIServiceHMI.log(10000000, 2032200, (long)n4);
                        hMIApplication.popupRemoved(n4, n2);
                    }
                } else {
                    logHMIServiceHMI.log(10000000, 2032201);
                }
            } else {
                logHMIServiceHMI.log(10000000, 2033986, (long)n4);
                this.g(n2);
            }
            if (this.K[n2].size() > 0) {
                Screen screen2 = ((q)this.K[n2].get((int)0)).f;
                this.a(n2, 0, screen2, ((q)this.K[n2].get((int)0)).b, ((q)this.K[n2].get((int)0)).j);
                if (((q)this.K[n2].get((int)0)).e) {
                    screen2.setLocked(true);
                }
                this.H[n2][0].g = ((q)this.K[n2].get((int)0)).g;
                this.H[n2][0].i = ((q)this.K[n2].get((int)0)).i;
                iRootWindow.add(screen2);
                int n5 = ((q)this.K[n2].get((int)0)).g;
                logHMIServiceHMI.log(10000000, 2033987, (long)n4, (long)n5);
                if (n4 != n5 && this.g(n4, n2) && (hMIApplication = this.d(n3)) != null) {
                    logHMIServiceHMI.log(10000000, 2033988, (long)n4);
                    hMIApplication.popupHidden(n4, n2);
                }
            } else {
                Screen screen3 = this.G[n2][0].f;
                if (this.I[n2][0].a != 0) {
                    Screen screen4 = this.d(this.I[n2][0].a, n2);
                    if (screen4 != null) {
                        screen4.setTerminal(HMITerminalRegistry.getTerminal(n2));
                        screen4.setState(this.I[n2][0].d);
                        this.a(n2, 0, screen4, this.I[n2][0].b, this.I[n2][0].j);
                        if (this.I[n2][0].e) {
                            screen4.setLocked(true);
                        }
                        iRootWindow.add(screen4);
                        this.G[n2][0].a(this.I[n2][0].a, this.I[n2][0].b, this.I[n2][0].c, this.I[n2][0].d, this.I[n2][0].e, screen4, this.I[n2][0].j);
                    }
                    this.I[n2][0].a = 0;
                } else if (screen3 != null) {
                    this.a(n2, 0, screen3, false, this.G[n2][0].j);
                    if (this.G[n2][0].e) {
                        screen3.setLocked(this.G[n2][0].e);
                    }
                    iRootWindow.add(screen3);
                }
            }
        }
        logHMIServiceHMI.log(10000000, 2032203);
    }

    public void removePopup(int n2) {
        this.removePopup(n2, Framework.isFrontMainUnit() ? 0 : -1);
    }

    public void removePopup(int n2, int n3) {
        this.removePopup(n2, n3, false);
    }

    public void removePopup(int n2, boolean bl) {
        this.removePopup(n2, Framework.isFrontMainUnit() ? 0 : -1, bl);
    }

    public void removePopup(int n2, int n3, boolean bl) {
        logHMIServiceHMI.log(10000000, 2033989, (long)n2, (long)n3);
        if (n3 == -1) {
            for (int i2 = 0; i2 < this.y.length; ++i2) {
                IRootWindow iRootWindow = this.y[i2];
                if (iRootWindow == null) continue;
                this.removePopup(n2, i2, bl);
            }
        } else {
            try {
                if (bl) {
                    if (EventQueue.isDispatchThread()) {
                        this.h(n2, n3);
                    }
                    EventQueue.invokeAndWait(new p(2, this, 0, n3, n2));
                }
                EventQueue.invokeLater(new p(2, this, 0, n3, n2));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032206, (Throwable)exception);
            }
        }
        logHMIServiceHMI.log(10000000, 2033990, (long)n2, (long)n3);
    }

    public void enablePopups() {
        logHMIServiceMain.log(10000000, 2032208);
        this.enablePopups(Framework.isFrontMainUnit() ? 0 : -1);
    }

    public void disablePopups() {
        logHMIServiceMain.log(10000000, 2032209);
        this.disablePopups(Framework.isFrontMainUnit() ? 0 : -1);
    }

    public void enablePopups(int n2) {
        logHMIServiceMain.log(10000000, 2032208);
        if (n2 == -1) {
            for (int i2 = 0; i2 < 6; ++i2) {
                this.L[i2] = false;
            }
        } else {
            this.L[n2] = false;
        }
    }

    public void disablePopups(int n2) {
        logHMIServiceMain.log(10000000, 2032209);
        if (n2 == -1) {
            for (int i2 = 0; i2 < 6; ++i2) {
                this.L[i2] = true;
            }
        } else {
            this.L[n2] = true;
        }
    }

    public void lockCurrentScreen(int n2, boolean bl) {
        logHMIServiceMain.log(10000000, 2032210);
        Screen screen = this.H[n2][0].f;
        if (screen != null) {
            screen.setLocked(bl);
        }
    }

    public HMIModel getModel(int n2) {
        return this.getModel(0, n2);
    }

    public HMIModel getModel(int n2, int n3) {
        HMIModel hMIModel = null;
        logHMIServiceMain.log(10000000, 2032211, (long)n3);
        HMIApplication hMIApplication = this.d(n3);
        if (hMIApplication != null) {
            logHMIServiceMain.log(10000000, 2032212, (Object)hMIApplication, (long)n3);
            hMIModel = hMIApplication.getModel(n2, n3);
        }
        logHMIServiceMain.log(10000000, 2032213, (long)n3);
        return hMIModel;
    }

    public static FwHMI getHMIServiceImpl() {
        return e;
    }

    public Object getServiceInstance() {
        return this;
    }

    public void setSkin(String string) {
        this.a(string, true);
    }

    private void a(String string, boolean bl) {
        logHMIServiceMain.log(1000000, 2032214, (Object)string);
        Framework.getSysApp().getCurrentSkinChoice().setValue("Evolution".equals(string) ? 0 : 1);
        if (string.equals(this.a)) {
            return;
        }
        if (!EventQueue.isDispatchThread()) {
            logHMIServiceMain.log(100000, 2032215);
        }
        logHMIServiceMain.log(1000000, 2032216, (Object)string);
        Framework.getStartupManager().setLastmodeSkin(string, bl);
        switch (this.T[0]) {
            case 0: {
                this.c(string);
                break;
            }
            case 1: {
                this.al = string;
                break;
            }
            case 2: {
                this.al = string;
            }
        }
    }

    private void f() {
        if (this.al != null) {
            int n2;
            logHMIServiceMain.log(10000000, 2032217);
            for (n2 = 0; n2 < 6; ++n2) {
                if (this.N[n2] == null) continue;
                HMITerminalRegistry.getTerminal(n2).getIAnimationController().releaseAnimation(this.N[n2]);
            }
            this.c(this.al);
            this.al = null;
            for (n2 = 0; n2 < 6; ++n2) {
                if (this.N[n2] == null) continue;
                this.N[n2] = HMITerminalRegistry.getTerminal(n2).getIAnimationController().getIAnimation();
                this.N[n2].addListener(M[n2]);
            }
        }
    }

    private void c(String string) {
        logHMIServiceMain.log(10000000, 2032218, (Object)string);
        HMIBundle[] hMIBundleArray = this.b(string);
        if (hMIBundleArray != null) {
            this.E = hMIBundleArray;
        }
        for (int i2 = 0; i2 < 6; ++i2) {
            if (this.G[i2][0].f == null) continue;
            this.a(0, 0, this.G[i2][0].f);
        }
        HMITerminalRegistry.setSkin(string);
        this.z = false;
        this.a = new String(string);
        logHMIServiceMain.log(10000000, 2032219, (Object)string);
    }

    public String getSkin() {
        return this.a;
    }

    public boolean isLoggingActive() {
        return LogManager.logDebug;
    }

    public void setLogging(boolean bl) {
        logHMIServiceMain.log(10000000, 2032220, bl);
        LogManager.logDebug = bl;
    }

    public void startLastMode(BundleContext bundleContext) {
        if (f) {
            System.err.println("############## FwHMI: call of startLastMode() ignored !!!");
            return;
        }
        f = true;
        super.startLastMode(bundleContext);
        e = this;
        logHMIServiceMain.log(10000000, 2032221);
        this.q = bundleContext.registerService((g == null ? (g = FwHMI.a("de.audi.atip.hmi.HMIService")) : g).getName(), (Object)this, null);
        logHMIServiceMain.log(10000000, 2032222, (Object)(g == null ? (g = FwHMI.a("de.audi.atip.hmi.HMIService")) : g).getName());
        this.q = bundleContext.registerService((h == null ? (h = FwHMI.a("de.audi.atip.i18n.I18NTarget")) : h).getName(), (Object)this, null);
        logHMIServiceMain.log(10000000, 2032222, (Object)(h == null ? (h = FwHMI.a("de.audi.atip.i18n.I18NTarget")) : h).getName());
        this.logTimestamp("Before GUI init.");
        this.B = new DisplayManager();
        this.B.startLastMode(bundleContext);
        this.i();
        IRootWindowImpl.hmiService = this;
        this.logTimestamp("After GUI init.");
        this.c = TghuEventQueue2.getInstance2();
        this.j();
        logHMIServiceMain.log(10000000, 2032223);
        this.d = new KbdHandlerDSI(null, bundleContext);
        this.ad = new FocusManager();
        this.Y = new ApplicationManagerGUI();
        this.W = new AudioAmplifierGUI();
        this.ac = new SharedHardkeysGUI();
        this.aa = new SDSManagerGUI();
        this.g();
        this.h();
        logHMIServiceMain.log(10000000, 2032224);
        this.F = new Hashtable();
        this.v = new ServiceTracker(bundleContext, (i == null ? (i = FwHMI.a("de.audi.atip.hmi.HMIBundle")) : i).getName(), (ServiceTrackerCustomizer)new j(this));
        this.v.open();
        logHMIServiceMain.log(10000000, 2032231);
        this.w = new ServiceTracker(bundleContext, (j == null ? (j = FwHMI.a("de.audi.atip.hmi.HMIApplication")) : j).getName(), (ServiceTrackerCustomizer)new k(this));
        this.w.open();
        this.af = new ServiceTracker(bundleContext, (k == null ? (k = FwHMI.a("org.dsi.ifc.infotainmentrecorder.DSIInfotainmentRecorder")) : k).getName(), (ServiceTrackerCustomizer)new l(this));
        this.af.open();
        if (this.d != null) {
            this.d.start(bundleContext);
        }
        this.a(Framework.getStartupManager().getLastmodeSkinName(), false);
        this.ag = new m(this, null);
        ErrorManager.getInstance().registerDumpInfoProvider(this.ag);
        if (!Framework.isFrontMainUnit()) {
            this.u = bundleContext.registerService((l == null ? (l = FwHMI.a("de.audi.atip.power.PowerEventListener")) : l).getName(), (Object)this.ad.getPowerEventListener(), null);
        }
        this.l();
        this.c.b.setHmiService(this);
        logHMIServiceMain.log(10000000, 2032241);
        this.logTimestamp("After LastMode-Activator.");
    }

    private void g() {
        for (int i2 = 0; i2 < this.y.length; ++i2) {
            if (this.y[i2] == null) continue;
            this.y[i2].addHardkeyListener(this.Y);
            this.y[i2].addHardkeyListener(this.W);
            this.y[i2].addHardkeyListener(this.ac);
            this.y[i2].addHardkeyListener(this.aa);
        }
    }

    private void h() {
        for (int i2 = 0; i2 < this.y.length; ++i2) {
            if (this.y[i2] == null) continue;
            this.y[i2].addTouchpadListener(this.ac);
        }
    }

    private void i() {
        try {
            if (Framework.isFrontMainUnit()) {
                this.y[0] = IRootWindowImpl.getInstance(0);
                if (Boolean.getBoolean("showcombi")) {
                    this.y[1] = IRootWindowImpl.getInstance(1);
                }
                if (Framework.isDualView()) {
                    this.y[2] = IRootWindowImpl.getInstance(2);
                }
            } else {
                this.y[3] = IRootWindowImpl.getInstance(3);
                this.y[4] = IRootWindowImpl.getInstance(4);
                this.y[5] = IRootWindowImpl.getInstance(5);
            }
        }
        catch (Throwable throwable) {
            throwable.printStackTrace();
        }
    }

    private void j() {
        ATIPEventListener[] aTIPEventListenerArray = Framework.isFrontMainUnit() ? (Framework.isDualView() ? new IRootWindow[]{IRootWindowImpl.getInstance(0), IRootWindowImpl.getInstance(1), IRootWindowImpl.getInstance(2)} : new IRootWindow[]{IRootWindowImpl.getInstance(0), IRootWindowImpl.getInstance(1)}) : new IRootWindow[]{IRootWindowImpl.getInstance(3), IRootWindowImpl.getInstance(4), IRootWindowImpl.getInstance(5)};
        this.A = new EventFactory(aTIPEventListenerArray);
    }

    public void start(BundleContext bundleContext) {
        super.start(bundleContext);
        this.B.start(bundleContext);
        this.r = bundleContext.registerService((m == null ? (m = FwHMI.a("de.audi.atip.diag.sw.SwDiagnosisGateway")) : m).getName(), (Object)new HMIDiagGateway(), null);
        this.s = bundleContext.registerService((l == null ? (l = FwHMI.a("de.audi.atip.power.PowerEventListener")) : l).getName(), (Object)this.d, null);
        this.t = bundleContext.registerService((n == null ? (n = FwHMI.a("de.audi.atip.interapp.RSESettingsEventListener")) : n).getName(), (Object)this.d, null);
        this.l();
        this.logTimestamp("After Activator.");
    }

    public void stop(BundleContext bundleContext) {
        logHMIServiceMain.log(10000000, 2032242);
        logHMIServiceMain.log(10000000, 2032243, (Object)this.w.getServices());
        logHMIServiceMain.log(10000000, 2032244, (Object)this.v.getServices());
        this.disConnectServiceFromVirtualGUI(this.Y, this.Z);
        this.Z = null;
        this.disConnectServiceFromVirtualGUI(this.W, this.X);
        this.X = null;
        this.disConnectServiceFromVirtualGUI(this.aa, this.ab);
        this.ab = null;
        if (this.v != null) {
            this.v.close();
        }
        if (this.w != null) {
            this.w.close();
        }
        if (this.q != null) {
            this.q.unregister();
        }
        if (this.r != null) {
            this.r.unregister();
        }
        if (this.s != null) {
            this.s.unregister();
            this.s = null;
        }
        if (this.u != null) {
            this.u.unregister();
            this.u = null;
        }
        if (this.t != null) {
            this.t.unregister();
            this.t = null;
        }
        super.stop(bundleContext);
    }

    int c() {
        return this.G[0][0].a;
    }

    protected void connectServiceWithVirtualGUI(VirtualGUI virtualGUI, HMIApplication hMIApplication) {
        int n2;
        logHMIServiceMain.log(10000000, 2032250);
        logHMIServiceMain.log(10000000, 2032251, (Object)virtualGUI);
        logHMIServiceMain.log(10000000, 2032252, (Object)hMIApplication);
        if (virtualGUI == null || hMIApplication == null) {
            return;
        }
        HMIView[] hMIViewArray = virtualGUI.getViews();
        HMIModel[] hMIModelArray = hMIApplication.getModels();
        logHMIServiceMain.log(10000000, 2032253, (Object)hMIViewArray);
        logHMIServiceMain.log(10000000, 2032254, (Object)hMIModelArray);
        if (hMIViewArray == null || hMIModelArray == null) {
            return;
        }
        logHMIServiceMain.log(10000000, "HMIServiceImpl.connectServiceWithVirtualGUI(): connecting views = " + hMIViewArray + ", with models = " + hMIModelArray);
        logHMIServiceMain.log(10000000, 2032255, (long)hMIViewArray.length);
        for (n2 = 0; n2 < hMIViewArray.length; ++n2) {
            if (hMIViewArray[n2] != null) {
                logHMIServiceMain.log(10000000, 2032256, (Object)hMIViewArray[n2], (Object)Integer.toHexString(hMIViewArray[n2].getModelID()));
                continue;
            }
            logHMIServiceMain.log(10000000, 2032257);
        }
        logHMIServiceMain.log(10000000, 2032258, (long)hMIModelArray.length);
        for (n2 = 0; n2 < hMIModelArray.length; ++n2) {
            if (hMIModelArray[n2] != null) {
                logHMIServiceMain.log(10000000, 2032256, (Object)hMIModelArray[n2], (Object)Integer.toHexString(hMIModelArray[n2].getID()));
                continue;
            }
            logHMIServiceMain.log(10000000, 2032259);
        }
        for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
            if (hMIViewArray[i2] == null) continue;
            n2 = hMIViewArray[i2].getModelID();
            for (int i3 = 0; i3 < hMIModelArray.length; ++i3) {
                if (hMIModelArray[i3] == null || n2 != hMIModelArray[i3].getID()) continue;
                logHMIServiceMain.log(10000000, 2032260, (Object)Integer.toHexString(n2));
                logHMIServiceMain.log(10000000, 2032261, (Object)hMIViewArray[i2], (Object)hMIModelArray[i3]);
                if (hMIViewArray[i2] != null) {
                    hMIViewArray[i2].setModel(hMIModelArray[i3]);
                }
                if (hMIModelArray[i3] == null) continue;
                hMIModelArray[i3].addReference();
            }
        }
        logHMIServiceMain.log(10000000, 2032262);
    }

    protected void disConnectServiceFromVirtualGUI(VirtualGUI virtualGUI, HMIApplication hMIApplication) {
        int n2;
        if (virtualGUI == null || hMIApplication == null) {
            return;
        }
        HMIView[] hMIViewArray = virtualGUI.getViews();
        HMIModel[] hMIModelArray = hMIApplication.getModels();
        if (hMIViewArray == null || hMIModelArray == null) {
            return;
        }
        logHMIServiceMain.log(10000000, 2032263, (Object)hMIViewArray, (Object)hMIModelArray);
        logHMIServiceMain.log(10000000, 2032264, (long)hMIViewArray.length);
        for (n2 = 0; n2 < hMIViewArray.length; ++n2) {
            if (hMIViewArray[n2] != null) {
                logHMIServiceMain.log(10000000, 2032256, (Object)hMIViewArray[n2], (Object)Integer.toHexString(hMIViewArray[n2].getModelID()));
                continue;
            }
            logHMIServiceMain.log(10000000, 2032257);
        }
        logHMIServiceMain.log(10000000, 2032265, (long)hMIModelArray.length);
        for (n2 = 0; n2 < hMIModelArray.length; ++n2) {
            if (hMIModelArray[n2] != null) {
                logHMIServiceMain.log(10000000, 2032256, (Object)hMIModelArray[n2], (Object)Integer.toHexString(hMIModelArray[n2].getID()));
                continue;
            }
            logHMIServiceMain.log(10000000, 2032259);
        }
        for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
            if (hMIViewArray[i2] == null) continue;
            n2 = hMIViewArray[i2].getModelID();
            for (int i3 = 0; i3 < hMIModelArray.length; ++i3) {
                if (hMIModelArray[i3] == null || n2 != hMIModelArray[i3].getID()) continue;
                logHMIServiceMain.log(10000000, 2032266, (Object)Integer.toHexString(n2));
                logHMIServiceMain.log(10000000, 2032267, (Object)hMIViewArray[i2], (Object)hMIModelArray[i3]);
                if (hMIViewArray[i2] != null) {
                    hMIViewArray[i2].setModel(null);
                }
                if (hMIModelArray[i3] == null) continue;
                hMIModelArray[i3].removeReference();
            }
        }
        logHMIServiceMain.log(10000000, 2032268);
    }

    protected void connectServiceWithVirtualGUINEW(VirtualGUI virtualGUI, HMIApplication hMIApplication) {
        int n2;
        logHMIServiceMain.log(10000000, 2032269, (Object)virtualGUI, (Object)hMIApplication);
        if (virtualGUI == null || hMIApplication == null) {
            return;
        }
        HMIView[] hMIViewArray = virtualGUI.getViews();
        logHMIServiceMain.log(10000000, 2032270, (Object)hMIViewArray);
        if (hMIViewArray == null) {
            return;
        }
        logHMIServiceMain.log(10000000, 2032271, (long)hMIViewArray.length);
        for (n2 = 0; n2 < hMIViewArray.length; ++n2) {
            if (hMIViewArray[n2] != null) {
                logHMIServiceMain.log(10000000, 2032256, (Object)hMIViewArray[n2], (Object)Integer.toHexString(hMIViewArray[n2].getModelID()));
            } else {
                logHMIServiceMain.log(10000000, 2032257);
            }
            if (hMIViewArray[n2] == null) continue;
            logHMIServiceMain.log(10000000, 2032272, (Object)hMIApplication.getVirtualButton(hMIViewArray[n2].getModelID()));
        }
        for (int i2 = 0; i2 < hMIViewArray.length; ++i2) {
            if (hMIViewArray[i2] == null) continue;
            n2 = hMIViewArray[i2].getModelID();
            ButtonModelGUI buttonModelGUI = hMIApplication.getVirtualButton(hMIViewArray[i2].getModelID());
            if (buttonModelGUI == null) continue;
            logHMIServiceMain.log(10000000, 2032273, (Object)Integer.toHexString(n2));
            logHMIServiceMain.log(10000000, 2032261, (Object)hMIViewArray[i2], (Object)buttonModelGUI);
            if (hMIViewArray[i2] == null) continue;
            if (hMIViewArray[i2] instanceof VirtualButtonMultiModelImpl) {
                ((VirtualButtonMultiModelImpl)hMIViewArray[i2]).addModel(buttonModelGUI);
                continue;
            }
            hMIViewArray[i2].setModel(buttonModelGUI);
        }
        logHMIServiceMain.log(10000000, 2032274);
    }

    public void setLanguage(int n2) {
        I18NTarget i18NTarget;
        boolean bl;
        if (n2 < 0) {
            if ((n2 = -1 * n2) > 1000) {
                n2 = 0;
            }
            bl = true;
        } else {
            bl = false;
        }
        logHMIServiceMain.log(10000000, 2032275, (long)n2, (long)this.b);
        logHMIServiceMain.log(10000000, 2032276, bl);
        if (bl && this.b == n2) {
            logHMIServiceMain.log(10000000, 2032277);
            return;
        }
        this.b = n2;
        Enumeration enumeration = this.F.elements();
        while (enumeration.hasMoreElements()) {
            enumeration.nextElement();
            for (int i2 = 0; i2 < this.E.length; ++i2) {
                HMIBundle hMIBundle = this.E[i2];
                if (hMIBundle == null || !(hMIBundle instanceof I18NTarget)) continue;
                i18NTarget = (I18NTarget)((Object)hMIBundle);
                logHMIServiceMain.log(10000000, 2032278, (Object)i18NTarget);
                i18NTarget.setLanguage(n2);
            }
        }
        if (!bl) {
            for (int i3 = 0; i3 < this.D.length; ++i3) {
                HMIApplication hMIApplication = this.D[i3];
                if (hMIApplication == null || !(hMIApplication instanceof I18NTarget)) continue;
                i18NTarget = (I18NTarget)((Object)hMIApplication);
                logHMIServiceMain.log(10000000, 2032279, (Object)i18NTarget);
                try {
                    i18NTarget.setLanguage(n2);
                    continue;
                }
                catch (Exception exception) {
                    logHMIServiceMain.log(10000, 2032280, (Object)exception.toString(), (Object)i18NTarget);
                }
            }
            if (this.ab instanceof I18NTarget) {
                ((I18NTarget)((Object)this.ab)).setLanguage(n2);
            }
            this.refreshTerminal(1);
            ArrayList arrayList = new ArrayList(6);
            if (Framework.isFrontMainUnit()) {
                arrayList.add(HMITerminalRegistry.getTerminal(0));
                if (Framework.isDualView()) {
                    arrayList.add(HMITerminalRegistry.getTerminal(2));
                }
            } else {
                arrayList.add(HMITerminalRegistry.getTerminal(3));
                arrayList.add(HMITerminalRegistry.getTerminal(4));
                arrayList.add(HMITerminalRegistry.getTerminal(5));
            }
            int n3 = arrayList.size();
            for (int i4 = 0; i4 < n3; ++i4) {
                IPartialPopupManager iPartialPopupManager;
                HMITerminal hMITerminal = (HMITerminal)arrayList.get(i4);
                if (!hMITerminal.isStarted() || (iPartialPopupManager = hMITerminal.getPartialPopupManager()) == null) continue;
                iPartialPopupManager.setLanguage(n2);
            }
        }
        logHMIServiceMain.log(10000000, 2033992);
    }

    private int k() {
        return this.d(Framework.getLanguageManager().getHMILanguage());
    }

    private int d(String string) {
        int n2 = 0;
        for (int i2 = 0; i2 < I18NTarget.LANGUAGES.length; ++i2) {
            if (!I18NTarget.LANGUAGES[i2].getCode().equals(string)) continue;
            n2 = i2;
            break;
        }
        return n2;
    }

    public void fireSMEvent(int n2, int n3) {
        logATIPEvent.log(10000000, 2032282, (long)n2, (long)n3);
        this.i(n2, 0);
        if (n2 == -1) {
            if (Framework.isFrontMainUnit()) {
                EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[0], 10201, 0, n3));
                EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[1], 10201, 1, n3));
            } else {
                EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[3], 10201, 3, n3));
                EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[4], 10201, 4, n3));
            }
        } else {
            EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[n2], 10201, n2, n3));
        }
    }

    private void i(int n2, int n3) {
        if (Framework.isFrontMainUnit()) {
            if (n2 == 0 && n3 != 0) {
                throw new IllegalArgumentException("FwHMI.fireSMEvent: Terminal MAIN does not support subterminals, subterminalID " + n3);
            }
            if (n2 == 3 || n2 == 4) {
                throw new IllegalArgumentException("FwHMI.fireSMEvent: Invalid smID for Front MU " + n2);
            }
        } else if (n2 == 0 || n2 == 2 || n2 == 1) {
            throw new IllegalArgumentException("FwHMI.fireSMEvent: Invalid smID for Rear MU " + n2);
        }
    }

    public void fireSMEventFromModelId(int n2, int n3) {
        this.fireSMEventFromModelId(n2, 0, n3);
    }

    public void fireSMEventFromModelId(int n2, int n3, int n4) {
        logATIPEvent.log(10000000, 2033993, (long)n2, (long)n3, (long)n4);
        this.i(n2, n3);
        if (n2 == -1) {
            for (int i2 = 0; i2 < this.H.length; ++i2) {
                Screen screen;
                if (this.H[i2] == null || (screen = this.j(i2, 0)) == null) continue;
                this.a(screen, n4, i2);
            }
        } else {
            Screen screen = this.j(n2, n3);
            this.a(screen, n4, n2);
        }
    }

    private Screen j(int n2, int n3) {
        Screen screen = null;
        if (n2 == 1) {
            screen = n3 == 0 || Framework.isConsolidatedCombiVersion() ? this.a() : this.H[n2][n3].f;
        } else if (this.H[n2][0] != null) {
            screen = this.H[n2][0].f;
        }
        return screen;
    }

    private void a(Screen screen, int n2, int n3) {
        if (screen != null) {
            int n4 = screen.getEventID(n2);
            logATIPEvent.log(10000000, 2033994, (long)n4);
            if (n4 > 0) {
                EventQueue.getEventSink().postEvent(new StateMachineEvent(this.y[n3], 10201, n3, n4));
            }
        } else {
            logATIPEvent.log(10000, 2033995, (long)n3, (long)n2);
        }
    }

    public void fireSDSEvent(int n2, int n3, int n4) {
        logATIPEvent.log(10000000, 2032283, (long)n2, (long)n3, (long)n4);
        EventQueue.getEventSink().postEvent(new SDSEvent(this.y[0], 10701, n2, n3, n4));
    }

    public void postModelUpdateEvent(ModelUpdateEvent modelUpdateEvent) {
        logATIPEvent.log(10000000, 2032284, (long)modelUpdateEvent.getID());
        EventQueue.getEventSink().postEvent(modelUpdateEvent);
    }

    public ModelUpdateEvent getModelUpdateEvent(int n2) {
        logATIPEvent.log(10000000, 2032285);
        return this.A.getModelUpdateEvent(n2);
    }

    public Object getImage(String string, int n2, int n3, int n4, int n5) {
        logHMIServiceMain.log(10000000, 2032286, (Object)string, (long)n3);
        Object object = HMITerminalRegistry.getTerminal(n2).getImageLoader().loadHybridImageViaPath(string, true, n3, n4, n5, n2);
        logHMIServiceMain.log(10000000, 2032287, object);
        return object;
    }

    public Object getImage(int n2, int n3, int n4, int n5, int n6) {
        return this.a(n2, n3, true, n4, n5, n6);
    }

    public Object getUncachedImage(int n2, int n3, int n4, int n5, int n6) {
        return this.a(n2, n3, false, n4, n5, n6);
    }

    private Object a(int n2, int n3, boolean bl, int n4, int n5, int n6) {
        logHMIServiceMain.log(10000000, 2032288, (long)n2, (long)n4, (long)(n2 / 10000));
        if (LogManager.logDebug) {
            System.out.println("LOG: getImage, ID = " + n2 + " Format = " + n4);
        }
        Object object = null;
        if (bl) {
            object = HMITerminalRegistry.getTerminal(n3).getImageLoader().getHybridImageFromCache(n2, n6, n3);
        }
        if (object == null) {
            object = AndroidAutoLink.loadTileIcon(n2, n3, bl, n5, n6);
        }
        if (object == null) {
            HMIBundle hMIBundle = this.e(n2);
            if (hMIBundle != null) {
                InputStream inputStream;
                String string;
                logHMIServiceMain.log(10000000, 2032289, (Object)hMIBundle);
                object = o ? ((string = hMIBundle.getImagePath(n2, n3)) != null ? HMITerminalRegistry.getTerminal(n3).getImageLoader().loadHybridImageViaFileName(n2, string, bl, n5, n6, n3) : HMITerminalRegistry.getTerminal(n3).getImageLoader().getHybridErrorImage()) : ((inputStream = hMIBundle.getImageInputStream(n2)) != null ? HMITerminalRegistry.getTerminal(n3).getImageLoader().loadHybridImageViaInputStream(n2, inputStream, bl, n5, n6, n3) : HMITerminalRegistry.getTerminal(n3).getImageLoader().getHybridErrorImage());
            } else {
                logHMIServiceMain.log(10000000, 2032290, (long)n2);
                object = HMITerminalRegistry.getTerminal(n3).getImageLoader().getHybridErrorImage();
            }
        }
        logHMIServiceMain.log(10000000, 2032287, object);
        return object;
    }

    public String getText(int n2) {
        String string;
        HMIBundle hMIBundle;
        if (n2 == AndroidAutoLink.TEXT_AUDI_CONNECT) {
            return "Android Auto";
        }
        logHMIServiceMain.log(10000000, 2032291, (long)n2, (long)(n2 / 10000));
        if (LogManager.logDebug) {
            System.out.println("LOG: getText, ID = " + n2);
        }
        if ((hMIBundle = this.e(n2)) != null) {
            logHMIServiceMain.log(10000000, 2032292, (Object)hMIBundle);
            string = hMIBundle.getText(n2);
        } else {
            logHMIServiceMain.log(10000, 2032293, (long)n2);
            string = "<ERROR>";
        }
        logHMIServiceMain.log(10000000, 2032294, (long)n2);
        logHMIServiceMain.log(10000000, 2032295, (Object)string);
        return string;
    }

    public void switchToDisplayContext(int n2, int n3, int n4, int n5) {
        logHMIServiceHMI.log(10000000, 2032296, (long)n2);
    }

    public IDisplayManager getDisplayManager() {
        return this.B;
    }

    public void takeScreenshot(int n2, String string) {
        this.B.takeScreenshot(n2, string);
    }

    public FocusManager getFocusManager() {
        return this.ad;
    }

    public void showPopin(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2032297, (long)n3);
        if (EventQueue.isDispatchThread()) {
            this.k(n2, n3);
        } else {
            try {
                EventQueue.invokeLater(new p(3, this, 0, n2, n3));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032298, (Throwable)exception);
            }
        }
    }

    private void k(int n2, int n3) {
        Screen screen = this.d(n3, n2);
        logHMIServiceHMI.log(10000000, 2032299, (Object)screen);
        if (screen != null) {
            if (!this.getPopins(n2).contains(screen)) {
                this.getPopins(n2).add(screen);
            } else {
                logHMIServiceHMI.log(100000, 2032300, (Object)screen);
            }
            if (!((PopinScreen)screen).isConnected()) {
                logHMIServiceHMI.log(10000000, 2032301);
                screen.setTerminal(HMITerminalRegistry.getTerminal(n2));
                Screen screen2 = this.H[n2][0].f;
                int n4 = this.H[n2][0].a;
                this.a(n2, 0, screen, true, null);
                this.H[n2][0].f = screen2;
                this.H[n2][0].a = n4;
            } else {
                logHMIServiceHMI.log(10000000, 2032302);
            }
            ((PopinScreen)screen).showPopin(an[n2], true);
            AndroidAutoScreen.onPopinsChanged(n2, this.getPopins(n2).size() > 0);
        }
    }

    public void removePopin(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2032303, (long)n3);
        if (EventQueue.isDispatchThread()) {
            this.l(n2, n3);
        } else {
            try {
                EventQueue.invokeLater(new p(4, this, 0, n2, n3));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032304, (Throwable)exception);
            }
        }
    }

    private void l(int n2, int n3) {
        Screen screen = this.d(n3, n2);
        if (screen != null) {
            this.getPopins(n2).remove(screen);
            ((PopinScreen)screen).hidePopin(an[n2], true);
            AndroidAutoScreen.onPopinsChanged(n2, this.getPopins(n2).size() > 0);
        }
    }

    static boolean d() {
        int n2 = 0;
        if (FwHMI.getHMIServiceImpl().getPopins(n2).size() > 0) {
            FwHMI.getHMIServiceImpl().removeAllPopins(n2);
            return true;
        }
        return false;
    }

    public void removeAllPopins(int n2) {
        logHMIServiceHMI.log(10000000, 2032305, (long)n2);
        if (EventQueue.isDispatchThread()) {
            ArrayList arrayList = FwHMI.getHMIServiceImpl().getPopins(n2);
            int n3 = arrayList.size();
            if (n3 > 0) {
                for (int i2 = 0; i2 < n3; ++i2) {
                    ((PopinScreen)arrayList.get(i2)).hidePopin(an[n2], true);
                }
                arrayList.clear();
                AndroidAutoScreen.onPopinsChanged(n2, false);
            }
        } else {
            try {
                EventQueue.invokeLater(new p(6, this, n2));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032306, (Throwable)exception);
            }
        }
    }

    public void replacePopin(int n2, int n3, int n4) {
        logHMIServiceHMI.log(10000000, 2032307, (long)n3, (long)n4);
        if (EventQueue.isDispatchThread()) {
            this.b(n2, n3, n4);
        } else {
            try {
                EventQueue.invokeLater(new p(5, this, 0, n2, n3, n4));
            }
            catch (Exception exception) {
                logHMIServiceHMI.log(10000000, 2032308, (Throwable)exception);
            }
        }
    }

    private void b(int n2, int n3, int n4) {
        Screen screen = this.d(n3, n2);
        Screen screen2 = this.d(n4, n2);
        if (screen != null && screen2 != null) {
            this.getPopins(n2).remove(screen);
            ((PopinScreen)screen).hidePopin(an[n2], false);
            Screen screen3 = this.H[n2][0].f;
            int n5 = this.H[n2][0].a;
            this.a(n2, 0, screen);
            this.H[n2][0].f = screen3;
            this.H[n2][0].a = n5;
            screen2.setTerminal(HMITerminalRegistry.getTerminal(n2));
            screen3 = this.H[n2][0].f;
            n5 = this.H[n2][0].a;
            this.a(n2, 0, screen2, true, null);
            this.H[n2][0].f = screen3;
            this.H[n2][0].a = n5;
            ((PopinScreen)screen2).showPopin(an[n2], false);
            this.getPopins(n2).add(screen2);
        }
    }

    public void popinShowAnimationFinished(int n2, int n3) {
        logHMIServiceHMI.log(10000000, 2032309, (long)n3);
        HMIApplication hMIApplication = this.d(n3);
        if (hMIApplication != null) {
            logHMIServiceHMI.log(10000000, 2032310, (long)n3);
            hMIApplication.popupVisible(n3, n2);
        }
    }

    public void popinHideAnimationFinished(int n2, int n3) {
        HMIApplication app;
        logHMIServiceHMI.log(10000000, 2032311, (long)n3);
        Screen screen = this.d(n3, n2);
        if (screen != null && !this.getPopins(n2).contains(screen)) {
            Screen savedScreen = this.H[n2][0].f;
            int n4 = this.H[n2][0].a;
            this.a(n2, 0, screen);
            this.H[n2][0].f = savedScreen;
            this.H[n2][0].a = n4;
        }
        if ((app = this.d(n3)) != null) {
            logHMIServiceHMI.log(10000000, 2032312, (long)n3);
            app.popupRemoved(n3, n2);
        }
        AndroidAutoScreen.onPopinsChanged(n2, this.getPopins(n2).size() > 0);
    }

    public ILegalDisclaimer getLegalDisclaimer() {
        return this.C;
    }

    private void l() {
        if (this.C == null) {
            int n2 = SysConst.getSysConst(29);
            if (Framework.isFrontMainUnit() && n2 == 1) {
                logDisclaimer.log(10000000, 2033996);
                this.C = new LegalDisclaimer(logDisclaimer);
            } else {
                logDisclaimer.log(10000000, 2033997, (long)n2);
            }
        } else {
            logDisclaimer.log(10000000, 2033998);
        }
    }

    public ArrayList getPopins(int n2) {
        return this.am[n2];
    }

    private ArrayList k(int n2) {
        ArrayList arrayList = new ArrayList(6);
        if (Framework.isFrontMainUnit()) {
            if (n2 == 0 || n2 == -1) {
                arrayList.add(HMITerminalRegistry.getTerminal(0));
            }
            if (Framework.isDualView() && (n2 == 2 || n2 == -1)) {
                arrayList.add(HMITerminalRegistry.getTerminal(2));
            }
        } else {
            if (n2 == 3 || n2 == -1) {
                arrayList.add(HMITerminalRegistry.getTerminal(3));
            }
            if (n2 == 4 || n2 == -1) {
                arrayList.add(HMITerminalRegistry.getTerminal(4));
            }
            if (n2 == 5 || n2 == -1) {
                arrayList.add(HMITerminalRegistry.getTerminal(5));
            }
        }
        return arrayList;
    }

    public void setPartialPopupsEnabled(int n2, boolean bl) {
        logHMIServiceHMI.log(10000000, 2033999, bl, (long)n2);
        if (EventQueue.isDispatchThread()) {
            ArrayList arrayList = this.k(n2);
            int n3 = arrayList.size();
            for (int i2 = 0; i2 < n3; ++i2) {
                HMITerminal hMITerminal = (HMITerminal)arrayList.get(i2);
                IPartialPopupManager iPartialPopupManager = hMITerminal.getPartialPopupManager();
                if (iPartialPopupManager == null) continue;
                iPartialPopupManager.setPartialPopupsEnabled(bl);
            }
        } else {
            EnablePartialPopupsEvent enablePartialPopupsEvent = new EnablePartialPopupsEvent((ATIPEventListener)IRootWindowImpl.getInstance(n2), bl);
            EventQueue.getInstance().postEvent(enablePartialPopupsEvent);
        }
    }

    public void showPartialPopups(int n2, int n3, int[] nArray) {
        logHMIServiceHMI.log(10000000, 2034000, (long)n3);
        if (this.H[n2][0].f.getID() == n3) {
            this.H[n2][0].f.showPartialPopups(nArray);
            this.H[n2][0].j = nArray;
        } else if (this.G[n2][0].f.getID() == n3) {
            this.G[n2][0].j = nArray;
        } else if (this.I[n2][0].a == n3) {
            this.I[n2][0].j = nArray;
        } else {
            logHMIServiceHMI.log(100000, 2034001, (long)n3);
        }
    }

    public void showPartialPopupsForPopup(int n2, int n3, int n4, int[] nArray) {
        logHMIServiceHMI.log(10000000, 2034002, (long)n3, (long)n4);
        q q2 = this.f(n3, n2);
        if (q2 != null && q2.g == n4) {
            if (this.H[n2][0].f.getID() == n3) {
                q2.f.showPartialPopups(nArray);
            }
            q2.j = nArray;
        } else {
            logHMIServiceHMI.log(100000, 2034003, (long)n3);
        }
    }

    public void removePartialPopups(int n2, int n3, int[] nArray) {
        logHMIServiceHMI.log(10000000, 2034004, (long)n3);
        if (this.H[n2][0].f.getID() == n3) {
            this.H[n2][0].f.hidePartialPopups(nArray);
            this.H[n2][0].j = null;
        }
        if (this.G[n2][0].f.getID() == n3) {
            this.G[n2][0].j = null;
        }
        if (this.I[n2][0].a == n3) {
            this.I[n2][0].j = null;
        }
    }

    public void removePartialPopupsFromPopup(int n2, int n3, int n4, int[] nArray) {
        logHMIServiceHMI.log(10000000, 2034005, (long)n3, (long)n4);
        q q2 = this.f(n3, n2);
        if (q2 != null && q2.g == n4) {
            if (this.H[n2][0].f.getID() == n3) {
                q2.f.hidePartialPopups(nArray);
            }
            q2.j = null;
        } else {
            logHMIServiceHMI.log(100000, 2034006, (long)n3);
        }
    }

    public SharedHardkeysGUI getSharedHardkeysGUI() {
        return this.ac;
    }

    static q[][] a(FwHMI fwHMI) {
        return fwHMI.G;
    }

    static q[][] b(FwHMI fwHMI) {
        return fwHMI.H;
    }

    static q[][] c(FwHMI fwHMI) {
        return fwHMI.I;
    }

    static ArrayList[] d(FwHMI fwHMI) {
        return fwHMI.K;
    }

    static boolean[] e(FwHMI fwHMI) {
        return fwHMI.L;
    }

    static int[] f(FwHMI fwHMI) {
        return fwHMI.T;
    }

    static void a(FwHMI fwHMI, int n2, int n3) {
        fwHMI.e(n2, n3);
    }

    static void b(FwHMI fwHMI, int n2, int n3) {
        fwHMI.h(n2, n3);
    }

    static void c(FwHMI fwHMI, int n2, int n3) {
        fwHMI.k(n2, n3);
    }

    static void d(FwHMI fwHMI, int n2, int n3) {
        fwHMI.l(n2, n3);
    }

    static void a(FwHMI fwHMI, int n2, int n3, int n4) {
        fwHMI.b(n2, n3, n4);
    }

    static void a(FwHMI fwHMI, int n2) {
        fwHMI.f(n2);
    }

    static Class a(String string) {
        try {
            return Class.forName(string);
        }
        catch (ClassNotFoundException classNotFoundException) {
            throw new NoClassDefFoundError(classNotFoundException.getMessage());
        }
    }

    static BundleContext g(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static void a(FwHMI fwHMI, String string, HMIBundle hMIBundle) {
        fwHMI.a(string, hMIBundle);
    }

    static void b(FwHMI fwHMI, String string, HMIBundle hMIBundle) {
        fwHMI.b(string, hMIBundle);
    }

    static BundleContext h(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static BundleContext i(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static ApplicationManagerGUI j(FwHMI fwHMI) {
        return fwHMI.Y;
    }

    static HMIApplication a(FwHMI fwHMI, HMIApplication hMIApplication) {
        fwHMI.Z = hMIApplication;
        return fwHMI.Z;
    }

    static AudioAmplifierGUI k(FwHMI fwHMI) {
        return fwHMI.W;
    }

    static HMIApplication b(FwHMI fwHMI, HMIApplication hMIApplication) {
        fwHMI.X = hMIApplication;
        return fwHMI.X;
    }

    static void c(FwHMI fwHMI, HMIApplication hMIApplication) {
        fwHMI.b(hMIApplication);
    }

    static SDSManagerGUI l(FwHMI fwHMI) {
        return fwHMI.aa;
    }

    static HMIApplication d(FwHMI fwHMI, HMIApplication hMIApplication) {
        fwHMI.ab = hMIApplication;
        return fwHMI.ab;
    }

    static SharedHardkeysGUI m(FwHMI fwHMI) {
        return fwHMI.ac;
    }

    static void e(FwHMI fwHMI, HMIApplication hMIApplication) {
        fwHMI.c(hMIApplication);
    }

    static BundleContext n(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static BundleContext o(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static BundleContext p(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static DSIInfotainmentRecorder a(FwHMI fwHMI, DSIInfotainmentRecorder dSIInfotainmentRecorder) {
        fwHMI.ae = dSIInfotainmentRecorder;
        return fwHMI.ae;
    }

    static BundleContext q(FwHMI fwHMI) {
        return fwHMI.bc;
    }

    static DSIInfotainmentRecorder r(FwHMI fwHMI) {
        return fwHMI.ae;
    }

    static {
        p = null;
        logHMIServiceHMI = Framework.getLogChannel("Fw.HMIService.HMI");
        logHMIServiceMain = Framework.getLogChannel("Fw.HMIService.Main");
        logATIPEvent = Framework.getLogChannel("Fw.ATIPEvent");
        logBenchmark = Framework.getLogChannel("Ext.Benchmark");
        logDiashow = Framework.getLogChannel("Ext.Diashow");
        logDisclaimer = Framework.getLogChannel("Fw.HMIService.Disclaimer");
        x = Framework.getLogChannel("Fw.ScreenCache");
        M = new n[6];
        O = new int[]{25, 25};
        P = new int[]{20, 20};
        Q = new int[]{48, 48};
        R = new int[]{47, 47};
        String string = System.getProperty("ImageRoot");
        o = string != null;
        an = new o[6];
    }
}

