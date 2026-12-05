package android.widget;

/** Maps list positions to fast-scroll sections. */
public interface SectionIndexer {
    Object[] getSections();
    int getPositionForSection(int sectionIndex);
    int getSectionForPosition(int position);
}
