package de.audi.tghu.system.sm;

import de.audi.atip.statemachine.SMServices;
import de.audi.tghu.fwhmi.AndroidAutoLink;

/**
 * Extends P1001's stock SystemSMM programmatically without decompiling/rebuilding
 * SystemSMM.java. Appends two states (composite + screen) under superstate 214
 * and three transitions (show, enter, exit to history superstate 66).
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public class AndroidAutoSystemSMM extends SystemSMM {
    private static final int PARENT_SUPERSTATE = 214;
    private static final int HISTORY_RETURN_STATE = 66;

    private int stComposite = -1;
    private int stScreen = -1;
    private int firstAddedTrans = Integer.MAX_VALUE;

    public AndroidAutoSystemSMM(int terminalId, String name) {
        super(terminalId, name);
    }

    public AndroidAutoSystemSMM(int terminalId, String name, int subterminalId) {
        super(terminalId, name, subterminalId);
    }

    protected void init() {
        super.init();
        try {
            this.initAndroidAuto();
        } catch (Throwable t) {
            AndroidAutoLink.log("AndroidAutoSystemSMM.init failed: " + t);
        }
    }

    private void initAndroidAuto() {
        int n = this.stateSuperstateList.length;
        int t = this.transFlagList.length;
        this.stComposite = n;
        this.stScreen = n + 1;
        this.firstAddedTrans = t;

        int trShow = t;
        int trEnter = t + 1;
        int trExit = t + 2;

        // Grow transition arrays by 3
        this.transFlagList = growInt(this.transFlagList, t + 3);
        this.transTrgtStateList = growInt2D(this.transTrgtStateList, t + 3);
        this.transTrgtFlagList = growInt2D(this.transTrgtFlagList, t + 3);

        this.transFlagList[trShow] = 0;
        this.transTrgtStateList[trShow] = new int[]{this.stComposite};
        this.transTrgtFlagList[trShow] = new int[]{0};

        this.transFlagList[trEnter] = 0;
        this.transTrgtStateList[trEnter] = new int[]{this.stScreen};
        this.transTrgtFlagList[trEnter] = new int[]{0};

        this.transFlagList[trExit] = 0;
        this.transTrgtStateList[trExit] = new int[]{HISTORY_RETURN_STATE};
        this.transTrgtFlagList[trExit] = new int[]{16};

        // Grow state arrays by 2
        this.stateSuperstateList = growInt(this.stateSuperstateList, n + 2);
        this.stateDHSList = growInt(this.stateDHSList, n + 2);
        this.stateFlagList = growInt(this.stateFlagList, n + 2);
        this.stateTriggerEventList = growInt2D(this.stateTriggerEventList, n + 2);
        this.stateOutTransList = growInt2D(this.stateOutTransList, n + 2);
        if (this.stateMediatorList != null) {
            this.stateMediatorList = growInt2D(this.stateMediatorList, n + 2);
        }

        // Composite AA state under main-app superstate 214
        this.stateSuperstateList[this.stComposite] = PARENT_SUPERSTATE;
        this.stateDHSList[this.stComposite] = -1;
        this.stateFlagList[this.stComposite] = 7;
        this.stateTriggerEventList[this.stComposite] = new int[]{1, AndroidAutoLink.EV_HIDE, AndroidAutoLink.EV_END};
        this.stateOutTransList[this.stComposite] = new int[]{trEnter, trExit, trExit};

        // Screen leaf state showing AndroidAutoScreen (ID 213)
        this.stateSuperstateList[this.stScreen] = this.stComposite;
        this.stateDHSList[this.stScreen] = AndroidAutoLink.SCREEN_ID;
        this.stateFlagList[this.stScreen] = 0;
        this.stateTriggerEventList[this.stScreen] = new int[0];
        this.stateOutTransList[this.stScreen] = new int[0];

        // Add EV_SHOW trigger on superstate 214 -> trShow
        this.stateTriggerEventList[PARENT_SUPERSTATE] = appendInt(
                this.stateTriggerEventList[PARENT_SUPERSTATE], AndroidAutoLink.EV_SHOW);
        this.stateOutTransList[PARENT_SUPERSTATE] = appendInt(
                this.stateOutTransList[PARENT_SUPERSTATE], trShow);

        AndroidAutoLink.log("SM wired: composite=" + this.stComposite
                + " screen=" + this.stScreen + " trShow=" + trShow);
    }

    public boolean checkGuard(int transId, int branchIdx) {
        if (transId >= this.firstAddedTrans) {
            return true;
        }
        return super.checkGuard(transId, branchIdx);
    }

    public void execTransitionAction(SMServices smServices, int transId, int branchIdx) {
        if (transId >= this.firstAddedTrans) {
            return;
        }
        super.execTransitionAction(smServices, transId, branchIdx);
    }

    public void execEnterAction(SMServices smServices, int stateId) {
        if (stateId == this.stComposite) {
            try {
                smServices.getKeyboardService().setHKIlluminationExclusive(
                        this.terminalID, AndroidAutoLink.getActiveHardkey(), true);
            } catch (Throwable ignored) {
            }
            AndroidAutoLink.onEntered(true);
            return;
        }
        if (stateId == this.stScreen) {
            return;
        }
        super.execEnterAction(smServices, stateId);
    }

    public void execExitAction(SMServices smServices, int stateId) {
        if (stateId == this.stComposite) {
            AndroidAutoLink.onEntered(false);
            return;
        }
        if (stateId == this.stScreen) {
            return;
        }
        super.execExitAction(smServices, stateId);
    }

    private static int[] growInt(int[] src, int newLen) {
        int[] dst = new int[newLen];
        if (src != null) {
            System.arraycopy(src, 0, dst, 0, src.length);
        }
        return dst;
    }

    private static int[][] growInt2D(int[][] src, int newLen) {
        int[][] dst = new int[newLen][];
        if (src != null) {
            System.arraycopy(src, 0, dst, 0, src.length);
        }
        return dst;
    }

    private static int[] appendInt(int[] src, int val) {
        int oldLen = src == null ? 0 : src.length;
        int[] dst = new int[oldLen + 1];
        if (src != null) {
            System.arraycopy(src, 0, dst, 0, oldLen);
        }
        dst[oldLen] = val;
        return dst;
    }
}
