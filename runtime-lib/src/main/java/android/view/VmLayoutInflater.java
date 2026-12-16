package android.view;

import android.content.Context;

/** Platform LayoutInflater backed by the VM resource layout engine. */
public class VmLayoutInflater extends LayoutInflater {
    public VmLayoutInflater(Context context) {
        super(context);
    }

    protected VmLayoutInflater(LayoutInflater original, Context newContext) {
        super(original, newContext);
    }

    @Override
    public LayoutInflater cloneInContext(Context newContext) {
        return new VmLayoutInflater(this, newContext);
    }

    @Override
    public View inflate(int resource, ViewGroup root, boolean attachToRoot) {
        return VmLayoutHost.inflate(this, resource, root, attachToRoot);
    }
}
