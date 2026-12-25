/*
 * Decompiled with CFR 0.152.
 */
package de.audi.tghu.navi.app.cluster;

import de.audi.atip.base.Framework;
import de.audi.atip.hmi.model.ModelGroup;
import de.audi.atip.hmi.modelaccess.ChoiceModelApp;
import de.audi.atip.hmi.modelaccess.DataModelApp;
import de.audi.atip.hmi.modelaccess.LabelModelApp;
import de.audi.atip.hmi.modelaccess.MetricsModelApp;
import de.audi.atip.log.LogChannel;
import de.audi.atip.metrics.DateMetric;
import de.audi.atip.metrics.Distance;
import de.audi.atip.sysapp.SysApp;
import de.audi.atip.sysapp.SystemModelBank;
import de.audi.tghu.navi.app.Navigation;
import de.audi.tghu.navi.app.cluster.ClusterInputListener;
import de.audi.tghu.navi.app.cluster.ClusterViewMode;
import de.audi.tghu.navi.app.cluster.KOMOService;
import de.audi.tghu.navi.app.command.DSIResponseContainer;
import de.audi.tghu.navi.app.rp.TripHandler;
import de.audi.tghu.navi.app.util.AdaptiveDateMetrics;
import de.audi.tghu.navi.app.util.LocationFormatter;
import de.audi.tghu.navi.app.util.Util;
import java.util.Date;
import org.dsi.ifc.navigation.DistanceToNextManeuver;
import org.dsi.ifc.navigation.Location;
import org.dsi.ifc.navigation.PosPosition;

public final class ClusterService {
    private static ClusterService a;
    private final SystemModelBank b;
    private final LogChannel c;
    private boolean d = false;
    private final DateMetric e = new AdaptiveDateMetrics(new Date(), 1);
    private final DateMetric f = new AdaptiveDateMetrics(new Date(), 3);
    private final Distance g = new Distance(0.0f, 2);
    private final Distance h = new Distance(0.0f, 2);
    private final ClusterViewMode i;
    private final ModelGroup j;
    private final ModelGroup k;
    private boolean l = false;
    private boolean m = false;
    private KOMOService n = null;
    private ClusterInputListener o = null;
    private boolean externalGuidance = false;

    private ClusterService() {
        this.b = SysApp.getInstance().getModelBank();
        this.c = Navigation.getClusterLogChannel();
        this.j = new ModelGroup();
        this.k = new ModelGroup();
        this.i = new ClusterViewMode();
        this.n = new KOMOService();
        this.o = new ClusterInputListener();
        ((LabelModelApp)((Object)this.b.getModel(520))).setText("");
        this.a();
    }

    public static synchronized ClusterService getInstance() {
        if (a == null) {
            a = new ClusterService();
        }
        return a;
    }

    private void a() {
        this.c.log(10000000, 262310);
        ((LabelModelApp)((Object)this.b.getModel(152))).setText("");
        ((ChoiceModelApp)((Object)this.b.getModel(525))).setValue(0);
        this.m = false;
        ((MetricsModelApp)((Object)this.b.getModel(1051))).setStatus(3);
        ((MetricsModelApp)((Object)this.b.getModel(1051))).setMetric(this.e);
        ((MetricsModelApp)((Object)this.b.getModel(144))).setStatus(3);
        ((MetricsModelApp)((Object)this.b.getModel(144))).setMetric(this.h);
        this.j.add(this.b.getModel(1051));
        this.j.add(this.b.getModel(144));
        ((MetricsModelApp)((Object)this.b.getModel(145))).setStatus(3);
        ((MetricsModelApp)((Object)this.b.getModel(145))).setMetric(this.g);
        ((ChoiceModelApp)((Object)this.b.getModel(521))).setValue(-1);
        this.l = false;
        this.k.add(this.b.getModel(145));
        this.k.add(this.b.getModel(521));
    }

    public synchronized void unitsChanged() {
        this.c.log(10000000, "ClusterService#unitsChanged()");
        this.refreshTravelParameters();
        this.refreshDistanceToNextManeuver();
    }

    public KOMOService getKomoService() {
        return this.n;
    }

    public ClusterViewMode getClusterViewMode() {
        return this.i;
    }

    public ClusterInputListener getClusterInputListener() {
        return this.o;
    }

    public void setMOSTFrameVisible(boolean bl) {
        this.c.log(10000000, "ClusterService#setMOSTFrameVisible( %1 )", bl);
        this.n.notifyVisibility(bl);
    }

    public void updateCurrentStreet(String string) {
        if (Util.isEmpty(string)) {
            this.c.log(10000000, 262311, (Object)string);
            string = "";
        }
        ((LabelModelApp)((Object)this.b.getModel(520))).setText(string);
        this.n.setCurrentStreet(string);
    }

    public void updateTurnToStreet(String string) {
        boolean bl = this.m = !Util.isEmpty(string);
        if (!this.m) {
            this.c.log(10000000, 262312, (Object)string);
            ((LabelModelApp)((Object)this.b.getModel(152))).setText("");
        }
        ((LabelModelApp)((Object)this.b.getModel(152))).setText(string);
        this.b();
        this.n.setTurnToStreet(string);
    }

    private void b() {
        this.c.log(10000000, 262313, this.m, this.l);
        // Overlay change: under external guidance (Android Auto) the turn's
        // street shows whenever there is one. Stock shows it only with the
        // bar graph near the turn, and the current street (520) otherwise,
        // which Android Auto leaves empty.
        if (this.m && (this.l || this.externalGuidance)) {
            ((ChoiceModelApp)((Object)this.b.getModel(525))).setValue(1);
        } else {
            ((ChoiceModelApp)((Object)this.b.getModel(525))).setValue(0);
        }
    }

    public void refreshDistanceToNextManeuver() {
        String string;
        DistanceToNextManeuver distanceToNextManeuver = DSIResponseContainer.getInstance().getDistanceToNextManeuver();
        if (distanceToNextManeuver == null) {
            this.c.log(10000000, 262314);
            return;
        }
        boolean bl = distanceToNextManeuver.showDistance;
        int n2 = distanceToNextManeuver.distance;
        this.l = distanceToNextManeuver.showBargraph;
        int n3 = distanceToNextManeuver.bargraph;
        if (bl && !this.l && n2 > 0) {
            this.g.setValue((float)n2 / 1000.0f);
            ((MetricsModelApp)((Object)this.b.getModel(145))).setMetric(this.g);
            Util.setModelStatus(this.b.getModel(145), 1);
            string = Util.formatDistance(n2, 5, 1, "", "");
        } else {
            Util.setModelStatus(this.b.getModel(145), 3);
            string = Util.getInvalidDistance("", "");
        }
        int n4 = this.l ? n3 : -1;
        ((ChoiceModelApp)((Object)this.b.getModel(521))).setValue(n4);
        this.b();
        this.k.flush();
        this.n.setDistanceToNextManeuverBG(string, this.l, (short)n3);
    }

    public void refreshTravelParameters() {
        Object tripData = TripHandler.getInstance().getTripData();
        try {
            Class tdClass = tripData.getClass();
            boolean etaModeActive = tdClass.getField("etaModeActive").getBoolean(tripData);
            boolean etaValid = tdClass.getField("etaValid").getBoolean(tripData);
            int distanceToNextDestination = tdClass.getField("distanceToNextDestination").getInt(tripData);
            if (etaModeActive) {
                long etaToNextDestination = tdClass.getField("etaToNextDestination").getLong(tripData);
                this.a(etaValid, etaToNextDestination, distanceToNextDestination);
            } else {
                long timeToNextDestination = tdClass.getField("timeToNextDestination").getLong(tripData);
                this.a(etaValid, timeToNextDestination * 1000L);
            }
            this.a(distanceToNextDestination);
        } catch (Exception e) {
            this.c.log(100000, "ClusterService#refreshTravelParameters() reflection error: %1", (Object)e);
        }
        this.j.flush();
    }

    private void a(boolean bl, long l2, int n2) {
        String string;
        if (bl && n2 > 0) {
            this.c.log(10000000, "ClusterService#updateArrivalTime() - flag for ETA set to %1 and distance = %2", bl, (long)n2);
            this.e.setDate(l2);
            ((MetricsModelApp)((Object)this.b.getModel(1051))).setMetric(this.e);
            Util.setModelStatus(this.b.getModel(1051), 1);
            string = Util.formatTime(l2, 1);
        } else {
            this.c.log(10000000, "ClusterService#updateArrivalTime() - flag for ETA set to %1 and distance = %2", bl, (long)n2);
            Util.setModelStatus(this.b.getModel(1051), 3);
            string = "--:--";
        }
        this.c.log(10000000, "ClusterService#updateArrivalTime() - arrivalTime = %1", (Object)string);
        this.n.setEstimatedTimeOfArrival(string);
    }

    private void a(boolean bl, long l2) {
        String string;
        if (bl) {
            this.f.setDate(l2);
            ((MetricsModelApp)((Object)this.b.getModel(1051))).setMetric(this.f);
            Util.setModelStatus(this.b.getModel(1051), 1);
            string = this.f.format(1, 1);
        } else {
            this.c.log(10000000, 262315);
            Util.setModelStatus(this.b.getModel(1051), 3);
            string = "---";
        }
        this.n.setRemainingTravelTime(string);
    }

    private void a(int n2) {
        String string;
        if (n2 > 0) {
            this.h.setValue((float)n2 / 1000.0f);
            ((MetricsModelApp)((Object)this.b.getModel(144))).setMetric(this.h);
            Util.setModelStatus(this.b.getModel(144), 1);
            string = Util.formatDistance(n2, 1, 1, "", "");
        } else {
            this.c.log(10000000, 262316);
            Util.setModelStatus(this.b.getModel(144), 3);
            string = Util.getInvalidDistance("", "");
        }
        this.n.setDistanceToNextDestination(string);
    }

    public void updateSoPosPosition(PosPosition posPosition) {
        short s2 = 0;
        if (posPosition != null) {
            s2 = (short)posPosition.getHeading();
        } else {
            this.c.log(100000, "ClusterService#updateSoPosPosition() - invalid soPosPosition!");
        }
        this.n.setVehicleHeading(s2);
    }

    public void updateSoPosPositionDescription(Location location) {
        String string = LocationFormatter.formatCity(location);
        this.n.setCityName(string);
    }

    public void updateRgDirectionToNextDestination(short s2) {
        this.n.setVehicleOrientation(s2);
    }

    /** The first different arrow strings Audi's own navigation sends, logged once each (aa-hmi.log). */
    private static final java.util.Vector seenRgi = new java.util.Vector();

    /** Logs a stock arrow string (not ours: those are logged by AndroidAutoLink) to check the format. */
    public static void recordRgi(short[] s) {
        try {
            if (s == null || seenRgi.size() >= 20) {
                return;
            }
            StringBuffer b = new StringBuffer();
            for (int i = 0; i < s.length; i++) {
                b.append(i == 0 ? "" : ",").append(s[i] & 0xffff);
            }
            String t = b.toString();
            if (seenRgi.contains(t)) {
                return;
            }
            seenRgi.addElement(t);
            de.audi.tghu.fwhmi.AndroidAutoLink.log("stock rgi " + t);
        } catch (Throwable ignored) {
        }
    }

    public void updateRGIString(short[] sArray) {
        if (!this.externalGuidance) {
            ClusterService.recordRgi(sArray);
        }
        if (sArray != null && sArray.length > 0) {
            this.d = true;
            ((DataModelApp)((Object)this.b.getModel(1053))).set(sArray);
        } else if (sArray != null && Framework.isConsolidatedCombiVersion()) {
            this.c.log(10000000, "[ClusterService#updateRGIData] - RGIString is empty create [dc, 0, 0]");
            sArray = new short[]{220, 0, 0};
            ((DataModelApp)((Object)this.b.getModel(1053))).set(sArray);
        } else {
            this.d = false;
            this.c.log(10000000, 262317);
        }
        this.c();
    }

    public void updateRgActive(boolean bl) {
        this.c.log(10000000, "ClusterService#updateRgActive( %1 )", bl);
        this.c();
        this.getClusterViewMode().refreshRGState();
        if (!bl) {
            this.a();
        }
    }

    public boolean isExternalGuidance() {
        return this.externalGuidance;
    }

    public void setExternalGuidance(boolean bl) {
        this.externalGuidance = bl;
        if (!bl && !DSIResponseContainer.getInstance().isRgActive()) {
            this.d = false;
            this.a();
            this.updateCurrentStreet("");
        }
        this.c();
        this.getClusterViewMode().refreshRGState();
    }

    public void updateExternalManeuverDistance(int n2) {
        String string;
        this.l = false;
        if (n2 > 0) {
            this.g.setValue((float)n2 / 1000.0f);
            ((MetricsModelApp)((Object)this.b.getModel(145))).setMetric(this.g);
            Util.setModelStatus(this.b.getModel(145), 1);
            string = Util.formatDistance(n2, 5, 1, "", "");
        } else {
            Util.setModelStatus(this.b.getModel(145), 3);
            string = Util.getInvalidDistance("", "");
        }
        ((ChoiceModelApp)((Object)this.b.getModel(521))).setValue(-1);
        this.b();
        this.k.flush();
        this.n.setDistanceToNextManeuverBG(string, false, (short)0);
    }

    public void updateExternalTravel(int n2, int n3) {
        if (n3 > 0) {
            // The HMI's clock, as stock TripHandler uses for its ETA: the
            // system clock (currentTimeMillis) is 1970 after a cold boot.
            long l2 = SysApp.getCurrentTime() + (long)n3 * 1000L;
            this.a(true, l2, n2);
        } else {
            this.a(false, 0L, 0);
        }
        this.a(n2);
        this.j.flush();
    }

    private void c() {
        boolean bl = DSIResponseContainer.getInstance().isRgActive() || this.externalGuidance;
        boolean bl2 = bl && this.d;
        this.c.log(10000000, "ClusterService#notifyCombiService() - rgActive: %1, rgiDataValid: %2, rgiValid: %3", bl, this.d, bl2);
        this.getClusterViewMode().setRGIValid(bl2);
    }

    public String toString() {
        StringBuffer stringBuffer = new StringBuffer();
        stringBuffer.append(this.n);
        stringBuffer.append(this.i);
        return stringBuffer.toString();
    }
}

