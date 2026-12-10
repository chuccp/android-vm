package com.dexvm.host.legacy;

import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_BOOL;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_BYTES;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_FLOAT;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_HANDLE;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_INT;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_POINT;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_RECT;
import static com.dexvm.host.legacy.UiBridgeProtocol.TYPE_STRING;

import com.dexvm.host.legacy.UiBridgeModels.Node;
import com.dexvm.host.legacy.UiBridgeModels.PatchOp;
import com.dexvm.host.legacy.UiBridgeModels.Prop;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Strict reader for the little-endian UIBR snapshot and patch segments. */
final class UiBridgeEnvelopeParser {
    static List<Node> parseFull(ByteBuffer buf) {
        int count = buf.getInt();
        List<Node> nodes = new ArrayList<>(count);
        for (int i = 0; i < count; i++) {
            Node node = new Node();
            node.objectId = buf.getInt();
            readHostHandleTail(buf);
            node.parentId = buf.getInt();
            node.childIndex = buf.getInt();
            node.guestViewId = buf.getInt();
            node.className = readStr16(buf);
            int props = buf.getShort() & 0xFFFF;
            for (int p = 0; p < props; p++) node.props.add(readProp(buf));
            nodes.add(node);
        }
        return nodes;
    }

    static List<PatchOp> parsePatch(ByteBuffer buf) {
        buf.getInt(); // base_revision
        int count = buf.getInt();
        List<PatchOp> ops = new ArrayList<>(count);
        for (int i = 0; i < count; i++) {
            PatchOp op = new PatchOp();
            op.op = buf.get() & 0xFF;
            buf.get();
            buf.getShort();
            op.objectId = buf.getInt();
            readHostHandleTail(buf);
            op.parentId = buf.getInt();
            op.childIndex = buf.getInt();
            op.guestViewId = buf.getInt();
            op.className = readStr16(buf);
            int props = buf.getShort() & 0xFFFF;
            for (int p = 0; p < props; p++) op.props.add(readProp(buf));
            ops.add(op);
        }
        return ops;
    }

    static int countDrawCommands(ByteBuffer buf, int drawBytes) {
        int end = buf.position() + drawBytes;
        if (drawBytes == 0) return 0;
        int count = scanDrawSegment(buf);
        if (buf.position() != end) {
            throw new IllegalStateException("ui-bridge: draw segment drift");
        }
        return count;
    }

    private static void readHostHandleTail(ByteBuffer buf) {
        buf.get();    // handle kind
        buf.get();    // reserved
        buf.getShort(); // reserved
    }

    private static Prop readProp(ByteBuffer buf) {
        Prop prop = new Prop();
        prop.key = buf.getShort() & 0xFFFF;
        prop.type = buf.get() & 0xFF;
        buf.get();
        switch (prop.type) {
            case TYPE_INT:
            case TYPE_BOOL:
                prop.i = buf.getInt();
                break;
            case TYPE_FLOAT:
                prop.f = buf.getFloat();
                break;
            case TYPE_STRING:
                prop.s = readStr16(buf);
                break;
            case TYPE_RECT:
                for (int i = 0; i < 4; i++) prop.rect[i] = buf.getInt();
                break;
            case TYPE_POINT:
                prop.rect[0] = buf.getInt();
                prop.rect[1] = buf.getInt();
                break;
            case TYPE_HANDLE:
                prop.i = buf.getInt();
                buf.get();
                buf.get();
                buf.getShort();
                break;
            case TYPE_BYTES: {
                int len = buf.getInt();
                if (len < 0 || len > buf.remaining()) {
                    throw new IllegalStateException("ui-bridge: bad bytes len " + len);
                }
                prop.bytes = new byte[len];
                buf.get(prop.bytes);
                break;
            }
            default:
                throw new IllegalStateException("ui-bridge: bad prop type " + prop.type);
        }
        return prop;
    }

    private static String readStr16(ByteBuffer buf) {
        int bytes = buf.getShort() & 0xFFFF;
        byte[] raw = new byte[bytes];
        buf.get(raw);
        return new String(raw, StandardCharsets.UTF_16LE);
    }

    private static int scanDrawSegment(ByteBuffer buf) {
        int count = buf.getInt();
        for (int i = 0; i < count; i++) {
            int op = buf.get() & 0xFF;
            buf.get();
            buf.getShort();
            buf.position(buf.position() + 4 * 4 + 8 * 4 + 4);
            if (op == 9) {
                int bytes = buf.getShort() & 0xFFFF;
                buf.position(buf.position() + bytes);
            } else if (op == 10) {
                int len = buf.getInt();
                buf.position(buf.position() + len * 4);
            } else {
                buf.getInt();
            }
        }
        return count;
    }

    private UiBridgeEnvelopeParser() {
    }
}
