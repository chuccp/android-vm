package java.util.prefs;

import java.util.EventObject;

public class NodeChangeEvent extends EventObject {
    private final Preferences parent;
    private final Preferences child;

    public NodeChangeEvent(Preferences parent, Preferences child) {
        super(parent);
        this.parent = parent;
        this.child = child;
    }
    public Preferences getParent() { return parent; }
    public Preferences getChild() { return child; }
}
