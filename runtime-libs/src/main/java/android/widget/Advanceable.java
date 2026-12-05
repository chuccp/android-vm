package android.widget;

/** Contract used by widgets that can be advanced by an animation host. */
public interface Advanceable {
    void advance();
    void fyiWillBeAdvancedByHostKThx();
}
