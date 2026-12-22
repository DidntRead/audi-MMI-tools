/*
 * Decompiled with CFR 0.152.
 */
package de.audi.tghu.fwhmi;

import de.audi.atip.base.Framework;
import de.audi.atip.hmi.IRootWindow;
import de.audi.atip.hmi.event.JoystickEvent;
import de.audi.atip.hmi.event.KeyEvent;
import de.audi.atip.hmi.event.KeyListener;
import de.audi.atip.hmi.event.MoveEvent;
import de.audi.atip.hmi.event.TouchEvent;
import de.audi.atip.hmi.event.TouchEventListener;
import de.audi.atip.hmi.event.TouchPadEventListener;
import de.audi.atip.hmi.event.WheelButtonEvent;
import de.audi.atip.hmi.modelaccess.ChoiceModelApp;
import de.audi.tghu.fwhmi.FwHMI;
import de.audi.tghu.fwhmi.IRootWindowImpl;
import de.audi.tghu.fwhmi.KbdHandlerDSI;
import de.audi.tghu.fwhmi.LogManager;
import java.util.Enumeration;
import java.util.Vector;

public class KeyEventDistributor
implements KeyListener,
TouchEventListener,
TouchPadEventListener {
    private Vector b;
    private Vector c;
    private IRootWindowImpl d;
    private IRootWindow e;
    ChoiceModelApp a;

    public KeyEventDistributor(Vector vector, IRootWindowImpl iRootWindowImpl) {
        this.b = vector;
        this.d = iRootWindowImpl;
        this.a();
        AndroidAutoLink.start();
    }

    public void setTouchpadListeners(Vector vector) {
        this.c = vector;
    }

    public void keyTurned(WheelButtonEvent wheelButtonEvent) {
        FwHMI.logATIPEvent.log(10000000, 2032333, (Object)wheelButtonEvent);
        int n2 = wheelButtonEvent.getKeyCode();
        if (LogManager.logDebug) {
            System.out.println("LOG: Event = WheelButtonEvent, key = " + KbdHandlerDSI.keyCodeToAudiText(wheelButtonEvent.getKeyCode()) + ", " + wheelButtonEvent);
        }
        if (n2 == 16) {
            if (this.b != null) {
                Enumeration enumeration = this.b.elements();
                while (enumeration.hasMoreElements()) {
                    FwHMI.logATIPEvent.log(10000000, 2032334);
                    ((KeyListener)enumeration.nextElement()).keyTurned(wheelButtonEvent);
                }
            }
        } else if (n2 == 20) {
            if (this.e == null) {
                this.e = IRootWindowImpl.getInstance(1);
            }
            if (this.e != null) {
                FwHMI.logATIPEvent.log(10000000, 2032335);
                if (this.e.getCurrentScreen() != null) {
                    FwHMI.logATIPEvent.log(10000000, 2034087);
                    this.e.getCurrentScreen().keyTurned(wheelButtonEvent);
                }
            }
        } else {
            if (n2 == 17) {
                this.c();
                if (FwHMI.d()) {
                    FwHMI.logATIPEvent.log(10000000, 2034088);
                    return;
                }
            }
            if (this.d.getCurrentScreen() != null) {
                FwHMI.logATIPEvent.log(10000000, 2032336);
                this.d.getCurrentScreen().keyTurned(wheelButtonEvent);
            }
        }
    }

    public void keyPressed(KeyEvent keyEvent) {
        if (AndroidAutoLink.handleKeyPressed(keyEvent, this)) {
            return;
        }
        this.dispatchRawKeyPressed(keyEvent);
    }

    void dispatchRawKeyPressed(KeyEvent keyEvent) {
        FwHMI.logATIPEvent.log(10000000, 2032337, (Object)keyEvent);
        int n2 = keyEvent.getKeyCode();
        if (LogManager.logDebug) {
            System.out.println("LOG: Event = KeyPressed, key = " + KbdHandlerDSI.keyCodeToAudiText(keyEvent.getKeyCode()));
        }
        boolean bl = false;
        if (n2 == 17 && KbdHandlerDSI.a != null) {
            bl = KbdHandlerDSI.a.startDDSPress();
        }
        if (this.a(n2)) {
            Framework.getHMIService().removeAllPopins(this.d.terminalID);
            FwHMI.b(this.d.terminalID);
        } else if (this.c(n2) || n2 == 15) {
            Framework.getHMIService().removeAllPopins(this.d.terminalID);
        } else if (n2 == 67) {
            Framework.getHMIService().removeAllPopins(this.d.terminalID);
            FwHMI.b(keyEvent.getTerminalID());
        } else if (n2 == 66) {
            Framework.getHMIService().removeAllPopins(this.d.terminalID);
        } else if (n2 == 49) {
            try {
                Framework.getMessageDistributor().sendMessage(68);
            }
            catch (NullPointerException nullPointerException) {
                FwHMI.logATIPEvent.log(100000, 2034089);
            }
        } else if (n2 == 18) {
            try {
                Framework.getMessageDistributor().sendMessage(67);
            }
            catch (NullPointerException nullPointerException) {
                FwHMI.logATIPEvent.log(100000, 2034090);
            }
        }
        if (n2 == 15) {
            if (this.d.getCurrentScreen() != null) {
                FwHMI.logATIPEvent.log(10000000, 2032339);
                this.d.getCurrentScreen().keyPressed(keyEvent);
            }
            if (keyEvent.isConsumed()) {
                if (bl) {
                    KbdHandlerDSI.a.endDDSPress();
                }
                return;
            }
        }
        if (this.b(n2) || n2 == 15 && !keyEvent.isConsumed()) {
            if (this.b != null) {
                Enumeration enumeration = this.b.elements();
                while (enumeration.hasMoreElements()) {
                    FwHMI.logATIPEvent.log(10000000, 2032340);
                    ((KeyListener)enumeration.nextElement()).keyPressed(keyEvent);
                }
            }
            if (n2 >= 43 && n2 <= 48 && this.d.getCurrentScreen() != null) {
                FwHMI.logATIPEvent.log(10000000, 2032339);
                FwHMI.getHMIServiceImpl().logTimestamp("KeyEventDistributor.keyPressed: sending KeyEvent to current screen");
                this.d.getCurrentScreen().keyPressed(keyEvent);
            }
        } else if (this.d(n2)) {
            if (this.e == null) {
                this.e = IRootWindowImpl.getInstance(1);
            }
            if (this.e != null) {
                FwHMI.logATIPEvent.log(10000000, 2032341);
                if (this.e.getCurrentScreen() != null) {
                    this.e.getCurrentScreen().keyPressed(keyEvent);
                }
            }
        } else if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2032339);
            FwHMI.getHMIServiceImpl().logTimestamp("KeyEventDistributor.keyPressed: sending KeyEvent to current screen");
            this.d.getCurrentScreen().keyPressed(keyEvent);
        }
        if (bl) {
            KbdHandlerDSI.a.endDDSPress();
        }
    }

    public void keyReleased(KeyEvent keyEvent) {
        if (AndroidAutoLink.handleKeyReleased(keyEvent, this)) {
            return;
        }
        FwHMI.logATIPEvent.log(10000000, 2032342, (Object)keyEvent);
        int n2 = keyEvent.getKeyCode();
        if (LogManager.logDebug) {
            System.out.println("LOG: Event = KeyReleased, key = " + KbdHandlerDSI.keyCodeToAudiText(n2));
        }
        if (n2 == 15) {
            if (this.d.getCurrentScreen() != null) {
                FwHMI.logATIPEvent.log(10000000, 2032343);
                this.d.getCurrentScreen().keyReleased(keyEvent);
            }
            if (keyEvent.isConsumed()) {
                return;
            }
        }
        if (this.b(n2) || n2 == 15 && !keyEvent.isConsumed()) {
            if (this.b != null) {
                Enumeration enumeration = this.b.elements();
                while (enumeration.hasMoreElements()) {
                    FwHMI.logATIPEvent.log(10000000, 2032344);
                    ((KeyListener)enumeration.nextElement()).keyReleased(keyEvent);
                }
            }
        } else if (this.d(n2)) {
            if (this.e == null) {
                this.e = IRootWindowImpl.getInstance(1);
            }
            if (this.e != null) {
                FwHMI.logATIPEvent.log(10000000, 2032345);
                if (this.e.getCurrentScreen() != null) {
                    this.e.getCurrentScreen().keyReleased(keyEvent);
                }
            }
        } else if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2032343);
            this.d.getCurrentScreen().keyReleased(keyEvent);
        }
    }

    public void keyMoved(JoystickEvent joystickEvent) {
        FwHMI.logATIPEvent.log(10000000, 2032346, (Object)joystickEvent);
        if (LogManager.logDebug) {
            System.out.println("LOG: Event = KeyMoved, key = " + KbdHandlerDSI.keyCodeToAudiText(joystickEvent.getKeyCode()));
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2032347);
            this.d.getCurrentScreen().keyMoved(joystickEvent);
        }
    }

    public void touchScreenPressed(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034091, (Object)touchEvent);
        if (this.d.getCurrentScreen() != null) {
            this.c();
            FwHMI.logATIPEvent.log(10000000, 2034092);
            this.d.getCurrentScreen().touchScreenPressed(touchEvent);
        }
    }

    public void touchScreenReleased(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034093, (Object)touchEvent);
        boolean bl = false;
        if (KbdHandlerDSI.a != null) {
            bl = KbdHandlerDSI.a.startDDSPress();
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034094);
            this.d.getCurrentScreen().touchScreenReleased(touchEvent);
            if (bl && !touchEvent.isConsumed()) {
                KbdHandlerDSI.a.cancelDDSPress();
            }
        }
        if (bl) {
            KbdHandlerDSI.a.endDDSPress();
        }
    }

    public void touchScreenCancelPressed(boolean bl) {
    }

    public void touchScreenEnterWidgetBounds(MoveEvent moveEvent) {
    }

    public void touchScreenExitWidgetBounds(MoveEvent moveEvent) {
    }

    public void touchPadPositionMoved(MoveEvent moveEvent) {
    }

    public void touchPadPressed(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034095, (Object)touchEvent);
        if (this.c != null) {
            Enumeration enumeration = this.c.elements();
            while (enumeration.hasMoreElements()) {
                FwHMI.logATIPEvent.log(10000000, 2034096);
                ((TouchPadEventListener)enumeration.nextElement()).touchPadPressed(touchEvent);
            }
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034097);
            this.d.getCurrentScreen().touchPadPressed(touchEvent);
        }
    }

    public void touchPadReleased(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034098, (Object)touchEvent);
        if (this.c != null) {
            Enumeration enumeration = this.c.elements();
            while (enumeration.hasMoreElements()) {
                FwHMI.logATIPEvent.log(10000000, 2034099);
                ((TouchPadEventListener)enumeration.nextElement()).touchPadReleased(touchEvent);
            }
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034100);
            this.d.getCurrentScreen().touchPadReleased(touchEvent);
        }
    }

    public void touchPadCharactersRecognized(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034101, (Object)touchEvent);
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034102);
            this.d.getCurrentScreen().touchPadCharactersRecognized(touchEvent);
        }
    }

    public void touchPadAbandoned(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034103, (Object)touchEvent);
        if (this.b(touchEvent.getCode()) && this.c != null) {
            Enumeration enumeration = this.c.elements();
            while (enumeration.hasMoreElements()) {
                FwHMI.logATIPEvent.log(10000000, 2034104);
                ((TouchPadEventListener)enumeration.nextElement()).touchPadAbandoned(touchEvent);
            }
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034105);
            this.d.getCurrentScreen().touchPadAbandoned(touchEvent);
        }
    }

    public void touchPadApproached(TouchEvent touchEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034106, (Object)touchEvent);
        if (this.b(touchEvent.getCode()) && this.c != null) {
            Enumeration enumeration = this.c.elements();
            while (enumeration.hasMoreElements()) {
                FwHMI.logATIPEvent.log(10000000, 2034107);
                ((TouchPadEventListener)enumeration.nextElement()).touchPadApproached(touchEvent);
            }
        }
        if (this.d.getCurrentScreen() != null) {
            FwHMI.logATIPEvent.log(10000000, 2034108);
            this.d.getCurrentScreen().touchPadApproached(touchEvent);
        }
    }

    public void touchScreenPositionMoved(MoveEvent moveEvent) {
        FwHMI.logATIPEvent.log(10000000, 2034109, (Object)moveEvent);
        if (this.d.getCurrentScreen() != null) {
            this.c();
            FwHMI.logATIPEvent.log(10000000, 2034110);
            this.d.getCurrentScreen().touchScreenPositionMoved(moveEvent);
        }
    }

    private boolean a(int n2) {
        return n2 == 1 || n2 == 2 || n2 == 3 || n2 == 4 || n2 == 5 || n2 == 6 || n2 == 7 || n2 == 8 || n2 == 34 || n2 == 35 || n2 == 36 || n2 == 55 || n2 == 59;
    }

    private boolean b(int n2) {
        return n2 == 1 || n2 == 2 || n2 == 3 || n2 == 4 || n2 == 5 || n2 == 6 || n2 == 7 || n2 == 8 || n2 == 24 || n2 == 25 || n2 == 18 || n2 == 34 || n2 == 35 || n2 == 36 || n2 == 23 || n2 == 28 || n2 == 19 || n2 == 49 || n2 == 53 || n2 == 54 || n2 == 43 || n2 == 44 || n2 == 45 || n2 == 46 || n2 == 47 || n2 == 48 || n2 == 21 || n2 == 27 || n2 == 13 || n2 == 14 || n2 == 16 || n2 == 55 || n2 == 50 || n2 == 51 || n2 == 58 || n2 == 59 || n2 == 60 || n2 == 62 || n2 == 63 || n2 == 61;
    }

    private boolean c(int n2) {
        return n2 == 9 || n2 == 11 || n2 == 12 || n2 == 10 || n2 == 56 || n2 == 57;
    }

    private boolean d(int n2) {
        return n2 == 20 || n2 == 19;
    }

    private void a() {
        this.a = (ChoiceModelApp)((Object)FwHMI.getHMIServiceImpl().getModel(205));
    }

    private boolean b() {
        if (this.a == null) {
            this.a();
        }
        return this.a != null && (this.a.getValue() == 8 || this.a.getValue() == 2 || this.a.getValue() == 9);
    }

    private void c() {
        if (this.b() && KbdHandlerDSI.a != null) {
            KbdHandlerDSI.a.multiModalInput();
        }
    }
}

