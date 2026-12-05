package android.widget;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;

public final class RemoteViews$RemoteCollectionItems implements Parcelable {
    private final ArrayList<Long> ids;
    private final ArrayList<RemoteViews> views;
    private final boolean stableIds;
    private final int viewTypeCount;

    RemoteViews$RemoteCollectionItems(ArrayList<Long> ids,
                                      ArrayList<RemoteViews> views,
                                      boolean stableIds,
                                      int viewTypeCount) {
        this.ids = ids;
        this.views = views;
        this.stableIds = stableIds;
        this.viewTypeCount = Math.max(1, viewTypeCount);
    }

    private RemoteViews$RemoteCollectionItems(Parcel in) {
        stableIds = in.readInt() != 0;
        viewTypeCount = in.readInt();
        int count = in.readInt();
        ids = new ArrayList<Long>(count);
        views = new ArrayList<RemoteViews>(count);
        for (int i = 0; i < count; i++) {
            ids.add(in.readLong());
            views.add(in.readParcelable(RemoteViews.class.getClassLoader()));
        }
    }

    public int getItemCount() { return ids.size(); }
    public long getItemId(int index) { return ids.get(index); }
    public RemoteViews getItemView(int index) { return views.get(index); }
    public int getViewTypeCount() { return viewTypeCount; }
    public boolean hasStableIds() { return stableIds; }
    @Override public int describeContents() { return 0; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(stableIds ? 1 : 0);
        out.writeInt(viewTypeCount);
        out.writeInt(ids.size());
        for (int i = 0; i < ids.size(); i++) {
            out.writeLong(ids.get(i));
            out.writeParcelable(views.get(i), flags);
        }
    }
    public static final Parcelable.Creator<RemoteViews$RemoteCollectionItems> CREATOR =
            new Parcelable.Creator<RemoteViews$RemoteCollectionItems>() {
                @Override public RemoteViews$RemoteCollectionItems createFromParcel(Parcel in) {
                    return new RemoteViews$RemoteCollectionItems(in);
                }
                @Override public RemoteViews$RemoteCollectionItems[] newArray(int size) {
                    return new RemoteViews$RemoteCollectionItems[size];
                }
            };

    public static final class Builder {
        private final ArrayList<Long> ids = new ArrayList<Long>();
        private final ArrayList<RemoteViews> views = new ArrayList<RemoteViews>();
        private boolean stableIds;
        private int viewTypeCount = 1;

        public Builder addItem(long id, RemoteViews view) {
            if (view == null) throw new NullPointerException("view");
            ids.add(id);
            views.add(view);
            return this;
        }
        public Builder setHasStableIds(boolean stableIds) {
            this.stableIds = stableIds;
            return this;
        }
        public Builder setViewTypeCount(int count) {
            if (count < 1) throw new IllegalArgumentException("viewTypeCount");
            viewTypeCount = count;
            return this;
        }
        public RemoteViews$RemoteCollectionItems build() {
            return new RemoteViews$RemoteCollectionItems(ids, views,
                    stableIds, viewTypeCount);
        }
    }
}
