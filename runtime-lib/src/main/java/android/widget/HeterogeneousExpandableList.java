package android.widget;

/** Guest 侧 android.widget.HeterogeneousExpandableList（lib owner）。 */
public interface HeterogeneousExpandableList {

    int getGroupType(int groupPosition);

    int getChildType(int groupPosition, int childPosition);

    int getGroupTypeCount();

    int getChildTypeCount();
}
