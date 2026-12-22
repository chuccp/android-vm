package sun.security.provider;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.security.cert.CRL;
import java.security.cert.CRLException;
import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.CertificateFactorySpi;
import java.security.cert.X509Certificate;
import java.util.Collection;
import java.util.Collections;
import java.util.List;

import javax.net.ssl.BridgedX509Decoder;

/** CertificateFactory "X.509" 通用实现（DER/PEM 流解析）。 */
public final class X509CertificateFactorySpi extends CertificateFactorySpi {
    public X509CertificateFactorySpi() {
    }

    @Override
    public Certificate engineGenerateCertificate(InputStream inStream)
            throws CertificateException {
        return BridgedX509Decoder.decodePemOrDer(readAll(inStream));
    }

    @Override
    public Collection<? extends Certificate> engineGenerateCertificates(InputStream inStream)
            throws CertificateException {
        List<X509Certificate> certs = BridgedX509Decoder.decodeAllPemOrDer(readAll(inStream));
        return Collections.unmodifiableList(certs);
    }

    @Override
    public CRL engineGenerateCRL(InputStream inStream) throws CRLException {
        throw new CRLException("CRL parsing not supported");
    }

    @Override
    public Collection<? extends CRL> engineGenerateCRLs(InputStream inStream)
            throws CRLException {
        return Collections.emptyList();
    }

    private static byte[] readAll(InputStream in) throws CertificateException {
        if (in == null) throw new CertificateException("null input stream");
        try {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            return out.toByteArray();
        } catch (IOException e) {
            throw new CertificateException("failed to read certificate stream", e);
        }
    }
}
