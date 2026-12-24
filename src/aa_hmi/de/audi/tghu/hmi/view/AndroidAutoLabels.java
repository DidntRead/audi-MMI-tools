package de.audi.tghu.hmi.view;

/**
 * Runtime text changes for the overlay's labels. AbstractLabelWidget.setText
 * only stores the string; the drawn text is rebuilt by updateText(), which
 * the stock widget calls only when it is connected. updateText is
 * protected, hence this helper in the widget's own package.
 * Java 1.1/1.2 compatible for IBM J9 2.3 (CDC/Foundation 1.0).
 */
public final class AndroidAutoLabels {
    private AndroidAutoLabels() {
    }

    /** Sets the text and redraws it if the label is on a connected screen. */
    public static void setText(LabelWidget label, String text) {
        if (label == null) {
            return;
        }
        label.setText(text);
        if (label.isConnected) {
            label.updateText();
        }
    }
}
