package android.graphics.pdf;

/**
 * Guest 侧 android.graphics.pdf.PdfRenderer（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PdfRenderer implements java.lang.AutoCloseable {

    public static final int DOCUMENT_LINEARIZED_TYPE_LINEARIZED = 1;
    public static final int DOCUMENT_LINEARIZED_TYPE_NON_LINEARIZED = 0;
    public static final int PDF_FORM_TYPE_ACRO_FORM = 1;
    public static final int PDF_FORM_TYPE_NONE = 0;
    public static final int PDF_FORM_TYPE_XFA_FOREGROUND = 3;
    public static final int PDF_FORM_TYPE_XFA_FULL = 2;

    public PdfRenderer() {
    }

    public PdfRenderer(android.os.ParcelFileDescriptor a0) {
    }

    public PdfRenderer(android.os.ParcelFileDescriptor a0, android.graphics.pdf.LoadParams a1) {
    }

    public void close() {
    }

    public int getPageCount() {
        return 0;
    }

    public boolean shouldScaleForPrinting() {
        return false;
    }

    public int getDocumentLinearizationType() {
        return 0;
    }

    public android.graphics.pdf.PdfRenderer.Page openPage(int a0) {
        return null;
    }

    public int getPdfFormType() {
        return 0;
    }

    public void write(android.os.ParcelFileDescriptor a0, boolean a1) {
    }

    public void finalize() {
    }

    public final class Page implements java.lang.AutoCloseable {

        public static final int RENDER_MODE_FOR_DISPLAY = 1;
        public static final int RENDER_MODE_FOR_PRINT = 2;

        public Page() {
        }

        public Page(android.graphics.pdf.PdfRenderer a0) {
        }

        public int getIndex() {
            return 0;
        }

        public int getWidth() {
            return 0;
        }

        public int getHeight() {
            return 0;
        }

        public void render(android.graphics.Bitmap a0, android.graphics.Rect a1, android.graphics.Matrix a2, int a3) {
        }

        public void render(android.graphics.Bitmap a0, android.graphics.Rect a1, android.graphics.Matrix a2, android.graphics.pdf.RenderParams a3) {
        }

        public java.util.List getTextContents() {
            return null;
        }

        public java.util.List getImageContents() {
            return null;
        }

        public java.util.List searchText(java.lang.String a0) {
            return null;
        }

        public android.graphics.pdf.models.selection.PageSelection selectContent(android.graphics.pdf.models.selection.SelectionBoundary a0, android.graphics.pdf.models.selection.SelectionBoundary a1) {
            return null;
        }

        public java.util.List getLinkContents() {
            return null;
        }

        public java.util.List getGotoLinks() {
            return null;
        }

        public java.util.List getFormWidgetInfos() {
            return null;
        }

        public java.util.List getFormWidgetInfos(int[] a0) {
            return null;
        }

        public android.graphics.pdf.models.FormWidgetInfo getFormWidgetInfoAtIndex(int a0) {
            return null;
        }

        public android.graphics.pdf.models.FormWidgetInfo getFormWidgetInfoAtPosition(int a0, int a1) {
            return null;
        }

        public java.util.List applyEdit(android.graphics.pdf.models.FormEditRecord a0) {
            return null;
        }

        public void close() {
        }

        public void finalize() {
        }
    }
}
