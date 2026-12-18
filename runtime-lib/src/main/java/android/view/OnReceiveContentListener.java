package android.view;

/**
 * Guest 侧 android.view.OnReceiveContentListener（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public interface OnReceiveContentListener {

    default android.view.ContentInfo onReceiveContent(android.view.View a0, android.view.ContentInfo a1) {
        return null;
    }
}
