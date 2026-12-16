package javax.xml.parsers;

import java.util.HashMap;
import org.xml.sax.EntityResolver;
import org.xml.sax.ErrorHandler;
import org.xml.sax.InputSource;
import org.xml.sax.SAXException;
import org.w3c.dom.DOMImplementation;
import org.w3c.dom.Document;
import org.apache.harmony.xml.dom.DOMImplementationImpl;

final class SimpleDocumentBuilderFactory extends DocumentBuilderFactory {
    private final HashMap<String, Object> attributes = new HashMap<String, Object>();
    private final HashMap<String, Boolean> features = new HashMap<String, Boolean>();

    public DocumentBuilder newDocumentBuilder() throws ParserConfigurationException {
        return new DocumentBuilder() {
            private boolean validating;
            private EntityResolver entityResolver;
            private ErrorHandler errorHandler;
            private final boolean nsAware = isNamespaceAware();

            public Document parse(InputSource is) throws SAXException, java.io.IOException {
                SimpleXmlReader reader = new SimpleXmlReader(nsAware);
                reader.setEntityResolver(entityResolver);
                reader.setErrorHandler(errorHandler);
                return reader.parseDocument(is);
            }
            public boolean isNamespaceAware() { return nsAware; }
            public boolean isValidating() { return validating; }
            public void setEntityResolver(EntityResolver er) { entityResolver = er; }
            public void setErrorHandler(ErrorHandler eh) { errorHandler = eh; }
            public Document newDocument() {
                return DOMImplementationImpl.getInstance().createDocument(null, null, null);
            }
            public DOMImplementation getDOMImplementation() {
                return DOMImplementationImpl.getInstance();
            }
        };
    }

    public void setAttribute(String name, Object value) throws IllegalArgumentException {
        attributes.put(name, value);
    }
    public Object getAttribute(String name) throws IllegalArgumentException {
        return attributes.get(name);
    }
    public void setFeature(String name, boolean value) throws ParserConfigurationException {
        features.put(name, Boolean.valueOf(value));
    }
    public boolean getFeature(String name) throws ParserConfigurationException {
        Boolean value = features.get(name);
        return value != null && value.booleanValue();
    }
}
