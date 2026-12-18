package android.hardware;

/**
 * Guest 侧 android.hardware.ConsumerIrManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class ConsumerIrManager {

    public ConsumerIrManager() {
    }

    public boolean hasIrEmitter() {
        return false;
    }

    public void transmit(int a0, int[] a1) {
    }

    public android.hardware.ConsumerIrManager.CarrierFrequencyRange[] getCarrierFrequencies() {
        return null;
    }

    public final class CarrierFrequencyRange {

        public CarrierFrequencyRange() {
        }

        public CarrierFrequencyRange(android.hardware.ConsumerIrManager a0, int a1, int a2) {
        }

        public int getMinFrequency() {
            return 0;
        }

        public int getMaxFrequency() {
            return 0;
        }
    }
}
