package javax.xml.parsers;

import org.xml.sax.SAXException;
import org.xml.sax.SAXNotRecognizedException;
import org.xml.sax.SAXNotSupportedException;

public abstract class SAXParserFactory {
    private boolean namespaceAware;
    private boolean validating;
    private boolean xincludeAware;

    protected SAXParserFactory() {}

    public static SAXParserFactory newInstance() { return new SimpleSAXParserFactory(); }
    public static SAXParserFactory newDefaultInstance() { return new SimpleSAXParserFactory(); }
    public static SAXParserFactory newDefaultNSInstance() {
        SAXParserFactory f = new SimpleSAXParserFactory();
        f.setNamespaceAware(true);
        return f;
    }
    public static SAXParserFactory newNSInstance() {
        SAXParserFactory f = new SimpleSAXParserFactory();
        f.setNamespaceAware(true);
        return f;
    }
    public static SAXParserFactory newNSInstance(String factoryClassName, ClassLoader classLoader) {
        return newNSInstance();
    }
    public static SAXParserFactory newInstance(String factoryClassName, ClassLoader classLoader) {
        try {
            Class<?> type = classLoader != null ? classLoader.loadClass(factoryClassName)
                    : Class.forName(factoryClassName);
            return (SAXParserFactory) type.newInstance();
        } catch (Throwable t) {
            throw new FactoryConfigurationError(t);
        }
    }

    public abstract SAXParser newSAXParser() throws ParserConfigurationException, SAXException;
    public void setNamespaceAware(boolean awareness) { namespaceAware = awareness; }
    public void setValidating(boolean validating) { this.validating = validating; }
    public boolean isNamespaceAware() { return namespaceAware; }
    public boolean isValidating() { return validating; }
    public abstract void setFeature(String name, boolean value)
            throws ParserConfigurationException, SAXNotRecognizedException, SAXNotSupportedException;
    public abstract boolean getFeature(String name)
            throws ParserConfigurationException, SAXNotRecognizedException, SAXNotSupportedException;
    public void setXIncludeAware(boolean state) { xincludeAware = state; }
    public boolean isXIncludeAware() { return xincludeAware; }
}
