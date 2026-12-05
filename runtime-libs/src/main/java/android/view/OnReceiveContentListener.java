package android.view;

/** Receives content that the platform could insert into a view. */
public interface OnReceiveContentListener {
    ContentInfo onReceiveContent(View view, ContentInfo payload);
}
