package javax.xml.parsers;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import org.w3c.dom.DOMImplementation;
import org.w3c.dom.Document;
import org.xml.sax.EntityResolver;
import org.xml.sax.ErrorHandler;
import org.xml.sax.InputSource;
import org.xml.sax.SAXException;

public abstract class DocumentBuilder {
    protected DocumentBuilder() {}

    public void reset() {}
    public Document parse(InputStream is) throws SAXException, IOException {
        return parse(new InputSource(is));
    }
    public Document parse(InputStream is, String systemId) throws SAXException, IOException {
        InputSource source = new InputSource(is);
        source.setSystemId(systemId);
        return parse(source);
    }
    public Document parse(String uri) throws SAXException, IOException {
        return parse(new InputSource(uri));
    }
    public Document parse(File f) throws SAXException, IOException {
        InputSource source = new InputSource(f.toURI().toString());
        return parse(source);
    }
    public abstract Document parse(InputSource is) throws SAXException, IOException;
    public abstract boolean isNamespaceAware();
    public abstract boolean isValidating();
    public abstract void setEntityResolver(EntityResolver er);
    public abstract void setErrorHandler(ErrorHandler eh);
    public abstract Document newDocument();
    public abstract DOMImplementation getDOMImplementation();
    public boolean isXIncludeAware() { return false; }
}
