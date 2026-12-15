package java.net;
import java.io.IOException;

class Inet4AddressImpl implements InetAddressImpl {
    public String getLocalHostName() throws UnknownHostException {
        return VmInet4AddressImpl.getLocalHostName(this);
    }

    public InetAddress[] lookupAllHostAddr(String hostname)
            throws UnknownHostException {
        return VmInet4AddressImpl.lookupAllHostAddr(this, hostname);
    }

    public String getHostByAddr(byte[] addr) throws UnknownHostException {
        return VmInet4AddressImpl.getHostByAddr(this, addr);
    }

    private boolean isReachable0(byte[] addr, int timeout, byte[] ifaddr, int ttl)
            throws IOException {
        return VmInet4AddressImpl.isReachable0(
                this, addr, timeout, ifaddr, ttl);
    }

    public synchronized InetAddress anyLocalAddress() {
        if (anyLocalAddress == null) {
            anyLocalAddress = new Inet4Address();
            anyLocalAddress.holder().hostName = "0.0.0.0";
        }
        return anyLocalAddress;
    }

    public synchronized InetAddress loopbackAddress() {
        if (loopbackAddress == null) {
            byte[] loopback = {0x7f,0x00,0x00,0x01};
            loopbackAddress = new Inet4Address("localhost", loopback);
        }
        return loopbackAddress;
    }

  public boolean isReachable(InetAddress addr, int timeout, NetworkInterface netif, int ttl) throws IOException {
      byte[] ifaddr = null;
      if (netif != null) {

          java.util.Enumeration<InetAddress> it = netif.getInetAddresses();
          InetAddress inetaddr = null;
          while (!(inetaddr instanceof Inet4Address) &&
                 it.hasMoreElements())
              inetaddr = it.nextElement();
          if (inetaddr instanceof Inet4Address)
              ifaddr = inetaddr.getAddress();
      }
      return isReachable0(addr.getAddress(), timeout, ifaddr, ttl);
  }
    private InetAddress      anyLocalAddress;
    private InetAddress      loopbackAddress;
}
