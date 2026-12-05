package android.widget;

/** Optional type-count extension for expandable adapters. */
public interface HeterogeneousExpandableList {
    int getGroupType(int groupPosition);

    int getChildType(int groupPosition, int childPosition);

    int getGroupTypeCount();

    int getChildTypeCount();
}
