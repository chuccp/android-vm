package android.transition;

import android.content.Context;
import android.view.ViewGroup;

/** Inflates Transition resources declared in an APK's transition XML. */
public class TransitionInflater {
    private final Context mContext;

    private TransitionInflater(Context context) {
        mContext = context;
    }

    public static TransitionInflater from(Context context) {
        return new TransitionInflater(context);
    }

    public Transition inflateTransition(int resource) {
        if (resource == 0) return null;
        // VM 动画时间线由宿主持有；保留非空 Transition 对象供调用方
        // 设置 duration/target/listener，不阻塞页面首帧创建。
        return new TransitionSet();
    }

    public TransitionManager inflateTransitionManager(int resource, ViewGroup sceneRoot) {
        return new TransitionManager();
    }
}
