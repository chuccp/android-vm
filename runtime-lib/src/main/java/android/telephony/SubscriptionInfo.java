package android.telephony;

/** Minimal guest side SubscriptionInfo carrier type. */
public class SubscriptionInfo {
    private final int mId;
    private final int mSimSlotIndex;
    private final CharSequence mDisplayName;
    private final CharSequence mCarrierName;

    public SubscriptionInfo(int id, int simSlotIndex, CharSequence displayName,
                            CharSequence carrierName) {
        mId = id;
        mSimSlotIndex = simSlotIndex;
        mDisplayName = displayName;
        mCarrierName = carrierName;
    }

    public int getSubscriptionId() { return mId; }
    public int getSimSlotIndex() { return mSimSlotIndex; }
    public CharSequence getDisplayName() { return mDisplayName; }
    public CharSequence getCarrierName() { return mCarrierName; }
    public String getCountryIso() { return ""; }
    public int getMcc() { return 0; }
    public int getMnc() { return 0; }
}
