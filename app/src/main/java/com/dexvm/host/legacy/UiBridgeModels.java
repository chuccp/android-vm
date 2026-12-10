package com.dexvm.host.legacy;

import java.util.ArrayList;
import java.util.List;

/** Parsed UI bridge values. Field names follow the wire model, not Android views. */
final class UiBridgeModels {
    static final class Prop {
        int key;
        int type;
        long i;
        float f;
        String s;
        byte[] bytes;
        final int[] rect = new int[4];

        int asInt() {
            return (int) i;
        }
    }

    static final class Node {
        int objectId;
        int parentId;
        int childIndex;
        int guestViewId = -1;
        String className = "";
        final List<Prop> props = new ArrayList<>();
        final List<Integer> children = new ArrayList<>();

        Prop prop(int key) {
            for (Prop prop : props) {
                if (prop.key == key) return prop;
            }
            return null;
        }
    }

    static final class PatchOp {
        int op;
        int objectId;
        int parentId;
        int childIndex;
        int guestViewId = -1;
        String className = "";
        final List<Prop> props = new ArrayList<>();
    }

    private UiBridgeModels() {
    }
}
