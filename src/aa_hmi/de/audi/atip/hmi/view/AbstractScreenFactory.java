package de.audi.atip.hmi.view;

import de.audi.atip.i18n.I18NTarget;
import de.audi.atip.util.ByteArrayData;
import java.io.IOException;
import java.io.InputStream;

/**
 * Overlay of P1001's AbstractScreenFactory (decompiled, behaviour unchanged)
 * with one addition: getText shows the system module's "Audi connect" text
 * (7126, the Main Menu tile's label) as "Android Auto". The Main Menu wizard
 * reads its tile labels here, not through FwHMI.getText.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public abstract class AbstractScreenFactory implements I18NTarget {
    public static final int ID_MULTIPLIER = 10000;
    public static final int TEXT_ID_OFFSET = 7000;
    public static final int IMG_ID_OFFSET = 8000;
    /** System module (HMISystemD4) "Audi connect" text id. */
    private static final int AA_TEXT_ID = 7126;
    private static final String AA_TEXT = "Android Auto";

    private static int a = 0;
    protected int moduleID;
    protected int currentLanguage = -1;
    private ByteArrayData b = null;
    public String combiSuffix = "";
    public boolean combiVariantChanged = false;
    private int c;

    protected AbstractScreenFactory(int n, int n2) {
        this.moduleID = n;
        this.c = n2;
        this.setLanguage(AbstractScreenFactory.a());
    }

    private static final int a() {
        return a;
    }

    public static final void setDefaultLanguage(int n) {
        a = n;
    }

    public Screen getScreen(int n, int n2) {
        int n3 = n / 10000;
        if (n3 != this.moduleID) {
            throw new IllegalArgumentException("wrong module id " + n3);
        }
        int n4 = n % 10000;
        if (n4 > this.c) {
            return this.createDefaultScreen(n, n2);
        }
        return this.createScreen(n, n2);
    }

    protected abstract Screen createScreen(int var1, int var2);

    protected abstract Screen createDefaultScreen(int var1, int var2);

    public abstract String getName();

    protected ClassLoader getResourceClassLoader() {
        return this.getClass().getClassLoader() != null ? this.getClass().getClassLoader() : ClassLoader.getSystemClassLoader();
    }

    public String getText(int n) {
        if (this.moduleID == 0 && n == AA_TEXT_ID) {
            return AA_TEXT;
        }
        try {
            String string = this.b.getString(n - this.moduleID * 10000 - 7000);
            if (string != null) {
                return string;
            }
            return "";
        } catch (Exception exception) {
            return "";
        }
    }

    public InputStream getImageInputStream(int n) {
        try {
            return this.getResourceClassLoader().getResource("images/" + this.getName() + "/" + n + ".png").openStream();
        } catch (Exception exception) {
            exception.printStackTrace();
            return null;
        }
    }

    public InputStream getImageInputStream(int n, int n2) {
        return this.getImageInputStream(n);
    }

    public String getImagePath(int n, int n2) {
        return this.getName() + "/" + n + ".png";
    }

    public void setLanguage(int n) {
        if (n == this.currentLanguage && !this.combiVariantChanged) {
            return;
        }
        String string = I18NTarget.LANGUAGES[n].gethmiCode();
        if (string == null) {
            string = I18NTarget.LANGUAGES[n].getCode();
        }
        InputStream inputStream = null;
        try {
            ClassLoader classLoader = this.getResourceClassLoader();
            inputStream = classLoader.getResourceAsStream("resources/" + this.getName() + "/strings_" + string + this.combiSuffix + ".data");
            if (inputStream == null) {
                inputStream = classLoader.getResourceAsStream("resources/" + this.getName() + "/strings_" + AbstractScreenFactory.a() + ".data");
            }
            if (inputStream == null) {
                inputStream = classLoader.getResourceAsStream("resources/" + this.getName() + "/strings.data");
            }
            if (inputStream != null) {
                this.b = new ByteArrayData(inputStream);
            }
            this.currentLanguage = n;
            this.combiVariantChanged = false;
        } catch (RuntimeException runtimeException) {
            this.b = null;
            runtimeException.printStackTrace();
            throw runtimeException;
        } finally {
            if (inputStream != null) {
                try {
                    inputStream.close();
                } catch (IOException iOException) {
                    iOException.printStackTrace();
                }
            }
        }
    }

    public int getLanguage() {
        return this.currentLanguage;
    }

    public void executeCondition(int n, int n2, HMIView[] hMIViewArray, int n3) {
    }

    public Screen[] getPartialPopups(int n) {
        return null;
    }
}
