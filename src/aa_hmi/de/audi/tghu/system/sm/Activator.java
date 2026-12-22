/*
 * Decompiled with CFR 0.152.
 */
package de.audi.tghu.system.sm;

import de.audi.atip.base.Framework;
import de.audi.tghu.statemachine.AbstractSMM;
import de.audi.tghu.statemachine.AbstractSMMActivator;
import de.audi.tghu.statemachine.JointUseDummySMM;
import de.audi.tghu.system.sm.AndroidAutoSystemSMM;
import de.audi.tghu.system.sm.JointUseSystemSMM;
import de.audi.tghu.system.sm.SystemSMM;

public class Activator
extends AbstractSMMActivator {
    public void init() {
        this.smmList = new AbstractSMM[7];
        if (Framework.isFrontMainUnit()) {
            this.smmList[0] = new AndroidAutoSystemSMM(0, "main");
            if (Framework.isDualView()) {
                this.smmList[2] = new SystemSMM(2, "frontPassenger");
            }
        } else {
            this.smmList[3] = new SystemSMM(3, "rearSeatLeft");
            this.smmList[4] = new SystemSMM(4, "rearSeatRight");
            if (!Boolean.getBoolean("disableJointMode")) {
                this.smmList[5] = new JointUseSystemSMM();
                this.smmList[6] = new JointUseDummySMM(5, "rearSeatJoint", 23, "NotNaviSMM", "DummyTLS");
            }
        }
        this.reqActionProxies = new int[]{3, 1, 2, 8, 20, 11, 4, 9, 5};
    }
}

