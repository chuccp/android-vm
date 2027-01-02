package android.content;

/**
 * Guest 侧 android.content.ClipData（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ClipData implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR =
            new android.os.Parcelable.Creator<ClipData>() {
                @Override
                public ClipData createFromParcel(android.os.Parcel in) {
                    return new ClipData();
                }

                @Override
                public ClipData[] newArray(int size) {
                    return new ClipData[size];
                }
            };

    public ClipData() {
    }

    public ClipData(java.lang.CharSequence a0, java.lang.String[] a1, android.content.ClipData.Item a2) {
    }

    public ClipData(android.content.ClipDescription a0, android.content.ClipData.Item a1) {
    }

    public ClipData(android.content.ClipData a0) {
    }

    public static android.content.ClipData newPlainText(java.lang.CharSequence a0, java.lang.CharSequence a1) {
        return null;
    }

    public static android.content.ClipData newHtmlText(java.lang.CharSequence a0, java.lang.CharSequence a1, java.lang.String a2) {
        return null;
    }

    public static android.content.ClipData newIntent(java.lang.CharSequence a0, android.content.Intent a1) {
        return null;
    }

    public static android.content.ClipData newUri(android.content.ContentResolver a0, java.lang.CharSequence a1, android.net.Uri a2) {
        return null;
    }

    public static android.content.ClipData newRawUri(java.lang.CharSequence a0, android.net.Uri a1) {
        return null;
    }

    public android.content.ClipDescription getDescription() {
        return null;
    }

    public void addItem(android.content.ClipData.Item a0) {
    }

    public void addItem(android.content.ContentResolver a0, android.content.ClipData.Item a1) {
    }

    public int getItemCount() {
        return 0;
    }

    public android.content.ClipData.Item getItemAt(int a0) {
        return null;
    }

    public java.lang.String toString() {
        return null;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }

    public class Item {

        public Item() {
        }

        public Item(java.lang.CharSequence a0) {
        }

        public Item(java.lang.CharSequence a0, java.lang.String a1) {
        }

        public Item(android.content.Intent a0) {
        }

        public Item(android.net.Uri a0) {
        }

        public Item(java.lang.CharSequence a0, android.content.Intent a1, android.net.Uri a2) {
        }

        public Item(java.lang.CharSequence a0, java.lang.String a1, android.content.Intent a2, android.net.Uri a3) {
        }

        public java.lang.CharSequence getText() {
            return null;
        }

        public java.lang.String getHtmlText() {
            return null;
        }

        public android.content.Intent getIntent() {
            return null;
        }

        public android.content.IntentSender getIntentSender() {
            return null;
        }

        public android.net.Uri getUri() {
            return null;
        }

        public android.view.textclassifier.TextLinks getTextLinks() {
            return null;
        }

        public java.lang.CharSequence coerceToText(android.content.Context a0) {
            return null;
        }

        public java.lang.CharSequence coerceToStyledText(android.content.Context a0) {
            return null;
        }

        public java.lang.String coerceToHtmlText(android.content.Context a0) {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }

        public final class Builder {

            public Builder() {
            }

            public android.content.ClipData.Item.Builder setText(java.lang.CharSequence a0) {
                return null;
            }

            public android.content.ClipData.Item.Builder setHtmlText(java.lang.String a0) {
                return null;
            }

            public android.content.ClipData.Item.Builder setIntent(android.content.Intent a0) {
                return null;
            }

            public android.content.ClipData.Item.Builder setIntentSender(android.content.IntentSender a0) {
                return null;
            }

            public android.content.ClipData.Item.Builder setUri(android.net.Uri a0) {
                return null;
            }

            public android.content.ClipData.Item build() {
                return null;
            }
        }
    }
}
