/*
 * Decompiled with CFR 0.152.
 */
package de.audi.tghu.navi.app.cluster;

import de.audi.atip.hmi.modelaccess.ChoiceModelApp;
import de.audi.atip.interapp.CombiService;
import de.audi.atip.log.LogChannel;
import de.audi.atip.sysapp.SysApp;
import de.audi.atip.sysapp.SysConst;
import de.audi.tghu.navi.app.Navigation;
import de.audi.tghu.navi.app.cluster.ClusterService;
import de.audi.tghu.navi.app.command.DSIResponseContainer;
import de.audi.tghu.navi.app.util.Util;

public class ClusterViewMode {
    public static final int VIEWMODE_RGI = 1;
    public static final int VIEWMODE_MOST = 2;
    private final LogChannel a = Navigation.getLogChannel();
    private CombiService b;
    private int c;
    private boolean d;
    private boolean e;
    private final ChoiceModelApp f = (ChoiceModelApp)((Object)SysApp.getInstance().getModelBank().getModel(1052));

    public ClusterViewMode() {
        ClusterViewMode clusterViewMode = this;
        synchronized (this) {
            this.c = 1;
            this.d = false;
            this.e = false;
            this.f.setValue(0);
            this.a();
            return;
        }
    }

    public void setCombiService(CombiService combiService) {
        this.a.log(10000000, "ClusterViewMode#setCombiService( %1 )", (Object)combiService);
        this.b = combiService;
        this.refreshRGState();
    }

    public void refreshRGState() {
        if (this.b != null) {
            this.a.log(10000000, "ClusterViewMode#refreshRGState()");
            boolean bl = DSIResponseContainer.getInstance().isRgActive() || ClusterService.getInstance().isExternalGuidance();
            this.b.updateRGState(bl ? 6 : 1);
        } else {
            this.a.log(100000, "ClusterViewMode#refreshRGState() - combiService not available!");
        }
    }

    public void setFavoredViewMode(int n2) {
        ClusterViewMode clusterViewMode = this;
        synchronized (this) {
            if (n2 == 2 && !Util.isClusterVariant(1)) {
                this.a.log(100000, "ClusterViewMode#setFavoredViewMode() - clusterVariant: %1! Unable to set VIEWMODE_MOST!", (long)SysConst.getSysConst(67));
                return;
            }
            if (this.c != n2) {
                this.a.log(10000000, "ClusterViewMode#setFavoredViewMode( %1 )", (Object)ClusterViewMode.viewModeToString(n2));
                ClusterService.getInstance().getKomoService().enableKomoView(n2 == 2);
                this.c = n2;
                this.a();
            }
            return;
        }
    }

    public void setRGIValid(boolean bl) {
        this.a.log(10000000, "[ClusterViewMode#setRGIValid] entered");
        ClusterViewMode clusterViewMode = this;
        synchronized (this) {
            if (this.d != bl) {
                this.a.log(10000000, "[ClusterViewMode#setRGIValid] this.rgiValid: %1, valid: %2", this.d, bl);
                this.d = bl;
                this.a();
            }
            this.a.log(10000000, "[ClusterViewMode#setRGIValid] left");
            return;
        }
    }

    public void setMOSTValid(boolean bl) {
        ClusterViewMode clusterViewMode = this;
        synchronized (this) {
            if (this.e != bl) {
                this.e = bl;
                this.a();
            }
            return;
        }
    }

    private void a() {
        int n2 = this.f.getValue();
        this.a.log(10000000, "ClusterViewMode#refreshViewMode() - current: %1, favored: %2", (Object)ClusterViewMode.viewModeToString(n2), (Object)ClusterViewMode.viewModeToString(this.c));
        switch (n2) {
            case 1: {
                if (this.c == 1) {
                    if (!this.d) {
                        this.a.log(100000, "ClusterViewMode#refreshViewMode() - RGI not longer valid!");
                        this.f.setValue(0);
                        break;
                    }
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - stay in RGI");
                    break;
                }
                if (this.c == 2) {
                    if (this.e) {
                        this.a.log(1000000, "ClusterViewMode#refreshViewMode() - switch to MOST");
                        this.f.setValue(2);
                        break;
                    }
                    if (!this.d) {
                        this.a.log(100000, "ClusterViewMode#refreshViewMode() - RGI not longer valid!");
                        this.f.setValue(0);
                        break;
                    }
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - MOST not ready, stay in RGI");
                    break;
                }
                this.a.log(100000, "ClusterViewMode#refreshViewMode() - favoredViewMode: %1 not valid!", (long)this.c);
                break;
            }
            case 2: {
                if (this.c == 1) {
                    if (this.d) {
                        this.a.log(1000000, "ClusterViewMode#refreshViewMode() - switch to RGI");
                        this.f.setValue(1);
                        break;
                    }
                    if (!this.e) {
                        this.a.log(100000, "ClusterViewMode#refreshViewMode() - MOST not longer valid!");
                        this.f.setValue(0);
                        break;
                    }
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - RGI not ready, stay in MOST");
                    break;
                }
                if (this.c == 2) {
                    if (!this.e) {
                        this.a.log(100000, "ClusterViewMode#refreshViewMode() - MOST not longer valid!");
                        this.f.setValue(0);
                        break;
                    }
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - stay in MOST");
                    break;
                }
                this.a.log(100000, "ClusterViewMode#refreshViewMode() - favoredViewMode: %1 not valid!", (long)this.c);
                break;
            }
            default: {
                if (this.c == 1 && this.d) {
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - switch to RGI");
                    this.f.setValue(1);
                    break;
                }
                if (this.c == 2 && this.e) {
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - switch to MOST");
                    this.f.setValue(2);
                    break;
                }
                // Overlay change: the map (MOST) favoured but not ready, as
                // under Android Auto's guidance where Audi's own map has no
                // route: show the arrows (RGI) instead of the compass. Stock
                // stays in the compass here, although from RGI it already
                // stays in RGI while MOST is not ready (case 1).
                if (this.c == 2 && this.d) {
                    this.a.log(1000000, "ClusterViewMode#refreshViewMode() - MOST not ready, switch to RGI");
                    this.f.setValue(1);
                    break;
                }
                this.a.log(1000000, "ClusterViewMode#refreshViewMode() - stay in COMPASS!");
            }
        }
    }

    public static final String viewModeToString(int n2) {
        String string;
        switch (n2) {
            case 0: {
                string = "COMPASS";
                break;
            }
            case 1: {
                string = "RGI";
                break;
            }
            case 2: {
                string = "MOST";
                break;
            }
            default: {
                string = "UNKNOWN";
            }
        }
        return string;
    }

    public String toString() {
        StringBuffer stringBuffer = new StringBuffer(103);
        stringBuffer.append(" combiService: ").append(this.b != null ? "available" : "n/a");
        stringBuffer.append("\n currentViewMode: ").append(ClusterViewMode.viewModeToString(this.f.getValue()));
        stringBuffer.append("\n favoredViewMode: ").append(ClusterViewMode.viewModeToString(this.c));
        stringBuffer.append("\n rgiValid: ").append(this.d);
        stringBuffer.append("\n mostValid: ").append(this.e);
        stringBuffer.append("\n clusterVariant: ").append(SysConst.getSysConst(67)).append('\n');
        return stringBuffer.toString();
    }
}

