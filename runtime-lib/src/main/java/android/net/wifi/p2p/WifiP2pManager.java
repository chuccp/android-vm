package android.net.wifi.p2p;

/**
 * Guest 侧 android.net.wifi.p2p.WifiP2pManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class WifiP2pManager {

    public static final java.lang.String ACTION_WIFI_P2P_LISTEN_STATE_CHANGED = "android.net.wifi.p2p.action.WIFI_P2P_LISTEN_STATE_CHANGED";
    public static final java.lang.String ACTION_WIFI_P2P_REQUEST_RESPONSE_CHANGED = "android.net.wifi.p2p.action.WIFI_P2P_REQUEST_RESPONSE_CHANGED";
    public static final int BUSY = 2;
    public static final int CONNECTION_REQUEST_ACCEPT = 0;
    public static final int CONNECTION_REQUEST_DEFER_SHOW_PIN_TO_SERVICE = 3;
    public static final int CONNECTION_REQUEST_DEFER_TO_SERVICE = 2;
    public static final int CONNECTION_REQUEST_REJECT = 1;
    public static final int ERROR = 0;
    public static final java.lang.String EXTRA_DISCOVERY_STATE = "discoveryState";
    public static final java.lang.String EXTRA_LISTEN_STATE = "android.net.wifi.p2p.extra.LISTEN_STATE";
    public static final java.lang.String EXTRA_NETWORK_INFO = "networkInfo";
    public static final java.lang.String EXTRA_P2P_DEVICE_LIST = "wifiP2pDeviceList";
    public static final java.lang.String EXTRA_REQUEST_CONFIG = "android.net.wifi.p2p.extra.REQUEST_CONFIG";
    public static final java.lang.String EXTRA_REQUEST_RESPONSE = "android.net.wifi.p2p.extra.REQUEST_RESPONSE";
    public static final java.lang.String EXTRA_WIFI_P2P_DEVICE = "wifiP2pDevice";
    public static final java.lang.String EXTRA_WIFI_P2P_GROUP = "p2pGroupInfo";
    public static final java.lang.String EXTRA_WIFI_P2P_INFO = "wifiP2pInfo";
    public static final java.lang.String EXTRA_WIFI_STATE = "wifi_p2p_state";
    public static final int GROUP_CREATION_FAILURE_REASON_CONNECTION_CANCELLED = 0;
    public static final int GROUP_CREATION_FAILURE_REASON_GROUP_REMOVED = 4;
    public static final int GROUP_CREATION_FAILURE_REASON_INVITATION_FAILED = 5;
    public static final int GROUP_CREATION_FAILURE_REASON_PROVISION_DISCOVERY_FAILED = 3;
    public static final int GROUP_CREATION_FAILURE_REASON_TIMED_OUT = 1;
    public static final int GROUP_CREATION_FAILURE_REASON_USER_REJECTED = 2;
    public static final int NO_SERVICE_REQUESTS = 3;
    public static final int P2P_UNSUPPORTED = 1;
    public static final java.lang.String WIFI_P2P_CONNECTION_CHANGED_ACTION = "android.net.wifi.p2p.CONNECTION_STATE_CHANGE";
    public static final java.lang.String WIFI_P2P_DISCOVERY_CHANGED_ACTION = "android.net.wifi.p2p.DISCOVERY_STATE_CHANGE";
    public static final int WIFI_P2P_DISCOVERY_STARTED = 2;
    public static final int WIFI_P2P_DISCOVERY_STOPPED = 1;
    public static final int WIFI_P2P_LISTEN_STARTED = 2;
    public static final int WIFI_P2P_LISTEN_STOPPED = 1;
    public static final java.lang.String WIFI_P2P_PEERS_CHANGED_ACTION = "android.net.wifi.p2p.PEERS_CHANGED";
    public static final int WIFI_P2P_SCAN_FULL = 0;
    public static final int WIFI_P2P_SCAN_SINGLE_FREQ = 2;
    public static final int WIFI_P2P_SCAN_SOCIAL = 1;
    public static final java.lang.String WIFI_P2P_STATE_CHANGED_ACTION = "android.net.wifi.p2p.STATE_CHANGED";
    public static final int WIFI_P2P_STATE_DISABLED = 1;
    public static final int WIFI_P2P_STATE_ENABLED = 2;
    public static final java.lang.String WIFI_P2P_THIS_DEVICE_CHANGED_ACTION = "android.net.wifi.p2p.THIS_DEVICE_CHANGED";

    public WifiP2pManager() {
    }

    public void registerWifiP2pListener(java.util.concurrent.Executor a0, android.net.wifi.p2p.WifiP2pManager.WifiP2pListener a1) {
    }

    public void unregisterWifiP2pListener(android.net.wifi.p2p.WifiP2pManager.WifiP2pListener a0) {
    }

    public android.net.wifi.p2p.WifiP2pManager.Channel initialize(android.content.Context a0, android.os.Looper a1, android.net.wifi.p2p.WifiP2pManager.ChannelListener a2) {
        return null;
    }

    public void discoverPeers(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void discoverPeersOnSocialChannels(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void discoverPeersOnSpecificFrequency(android.net.wifi.p2p.WifiP2pManager.Channel a0, int a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void startPeerDiscovery(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pDiscoveryConfig a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void stopPeerDiscovery(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void connect(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pConfig a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void cancelConnect(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void createGroup(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void createGroup(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pConfig a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void removeGroup(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void startListening(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void stopListening(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void addLocalService(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.nsd.WifiP2pServiceInfo a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void removeLocalService(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.nsd.WifiP2pServiceInfo a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void clearLocalServices(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void setServiceResponseListener(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ServiceResponseListener a1) {
    }

    public void setDnsSdResponseListeners(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.DnsSdServiceResponseListener a1, android.net.wifi.p2p.WifiP2pManager.DnsSdTxtRecordListener a2) {
    }

    public void setUpnpServiceResponseListener(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.UpnpServiceResponseListener a1) {
    }

    public void discoverServices(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void addServiceRequest(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.nsd.WifiP2pServiceRequest a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void removeServiceRequest(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.nsd.WifiP2pServiceRequest a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void clearServiceRequests(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ActionListener a1) {
    }

    public void requestPeers(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.PeerListListener a1) {
    }

    public void requestConnectionInfo(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.ConnectionInfoListener a1) {
    }

    public void requestGroupInfo(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.GroupInfoListener a1) {
    }

    public void setWfdInfo(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pWfdInfo a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void removeClient(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.MacAddress a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public boolean isSetVendorElementsSupported() {
        return false;
    }

    public boolean isChannelConstrainedDiscoverySupported() {
        return false;
    }

    public boolean isGroupClientRemovalSupported() {
        return false;
    }

    public boolean isGroupOwnerIPv6LinkLocalAddressProvided() {
        return false;
    }

    public void requestP2pState(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.P2pStateListener a1) {
    }

    public void requestDiscoveryState(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.DiscoveryStateListener a1) {
    }

    public void getListenState(android.net.wifi.p2p.WifiP2pManager.Channel a0, java.util.concurrent.Executor a1, java.util.function.Consumer a2) {
    }

    public void requestNetworkInfo(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.NetworkInfoListener a1) {
    }

    public void requestDeviceInfo(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.wifi.p2p.WifiP2pManager.DeviceInfoListener a1) {
    }

    public void addExternalApprover(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.MacAddress a1, android.net.wifi.p2p.WifiP2pManager.ExternalApproverRequestListener a2) {
    }

    public void removeExternalApprover(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.MacAddress a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public void setConnectionRequestResult(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.MacAddress a1, int a2, android.net.wifi.p2p.WifiP2pManager.ActionListener a3) {
    }

    public void setConnectionRequestResult(android.net.wifi.p2p.WifiP2pManager.Channel a0, android.net.MacAddress a1, int a2, java.lang.String a3, android.net.wifi.p2p.WifiP2pManager.ActionListener a4) {
    }

    public void setVendorElements(android.net.wifi.p2p.WifiP2pManager.Channel a0, java.util.List a1, android.net.wifi.p2p.WifiP2pManager.ActionListener a2) {
    }

    public static int getP2pMaxAllowedVendorElementsLengthBytes() {
        return 0;
    }

    public interface ActionListener {

        default void onSuccess() {
        }

        default void onFailure(int a0) {
        }
    }

    public class Channel implements java.lang.AutoCloseable {

        public Channel() {
        }

        public void close() {
        }

        public void finalize() {
        }
    }

    public interface ChannelListener {

        default void onChannelDisconnected() {
        }
    }

    public interface ConnectionInfoListener {

        default void onConnectionInfoAvailable(android.net.wifi.p2p.WifiP2pInfo a0) {
        }
    }

    public interface DeviceInfoListener {

        default void onDeviceInfoAvailable(android.net.wifi.p2p.WifiP2pDevice a0) {
        }
    }

    public interface DiscoveryStateListener {

        default void onDiscoveryStateAvailable(int a0) {
        }
    }

    public interface DnsSdServiceResponseListener {

        default void onDnsSdServiceAvailable(java.lang.String a0, java.lang.String a1, android.net.wifi.p2p.WifiP2pDevice a2) {
        }
    }

    public interface DnsSdTxtRecordListener {

        default void onDnsSdTxtRecordAvailable(java.lang.String a0, java.util.Map a1, android.net.wifi.p2p.WifiP2pDevice a2) {
        }
    }

    public interface ExternalApproverRequestListener {

        public static final int APPROVER_DETACH_REASON_CLOSE = 3;
        public static final int APPROVER_DETACH_REASON_FAILURE = 1;
        public static final int APPROVER_DETACH_REASON_REMOVE = 0;
        public static final int APPROVER_DETACH_REASON_REPLACE = 2;
        public static final int REQUEST_TYPE_INVITATION = 1;
        public static final int REQUEST_TYPE_JOIN = 2;
        public static final int REQUEST_TYPE_NEGOTIATION = 0;

        default void onAttached(android.net.MacAddress a0) {
        }

        default void onDetached(android.net.MacAddress a0, int a1) {
        }

        default void onConnectionRequested(int a0, android.net.wifi.p2p.WifiP2pConfig a1, android.net.wifi.p2p.WifiP2pDevice a2) {
        }

        default void onPinGenerated(android.net.MacAddress a0, java.lang.String a1) {
        }
    }

    public interface GroupInfoListener {

        default void onGroupInfoAvailable(android.net.wifi.p2p.WifiP2pGroup a0) {
        }
    }

    public interface NetworkInfoListener {

        default void onNetworkInfoAvailable(android.net.NetworkInfo a0) {
        }
    }

    public interface P2pStateListener {

        default void onP2pStateAvailable(int a0) {
        }
    }

    public interface PeerListListener {

        default void onPeersAvailable(android.net.wifi.p2p.WifiP2pDeviceList a0) {
        }
    }

    public interface ServiceResponseListener {

        default void onServiceAvailable(int a0, byte[] a1, android.net.wifi.p2p.WifiP2pDevice a2) {
        }
    }

    public interface UpnpServiceResponseListener {

        default void onUpnpServiceAvailable(java.util.List a0, android.net.wifi.p2p.WifiP2pDevice a1) {
        }
    }

    public interface WifiP2pListener {

        default void onP2pStateChanged(int a0) {
        }

        default void onDiscoveryStateChanged(int a0) {
        }

        default void onListenStateChanged(int a0) {
        }

        default void onDeviceConfigurationChanged(android.net.wifi.p2p.WifiP2pDevice a0) {
        }

        default void onPeerListChanged(android.net.wifi.p2p.WifiP2pDeviceList a0) {
        }

        default void onGroupCreating() {
        }

        default void onGroupNegotiationRejectedByUser() {
        }

        default void onGroupCreationFailed(int a0) {
        }

        default void onGroupCreated(android.net.wifi.p2p.WifiP2pInfo a0, android.net.wifi.p2p.WifiP2pGroup a1) {
        }

        default void onPeerClientJoined(android.net.wifi.p2p.WifiP2pInfo a0, android.net.wifi.p2p.WifiP2pGroup a1) {
        }

        default void onPeerClientDisconnected(android.net.wifi.p2p.WifiP2pInfo a0, android.net.wifi.p2p.WifiP2pGroup a1) {
        }

        default void onFrequencyChanged(android.net.wifi.p2p.WifiP2pInfo a0, android.net.wifi.p2p.WifiP2pGroup a1) {
        }

        default void onGroupRemoved() {
        }
    }
}
