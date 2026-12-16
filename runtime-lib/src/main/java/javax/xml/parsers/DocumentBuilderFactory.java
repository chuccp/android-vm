package javax.xml.parsers;


public abstract class DocumentBuilderFactory {
    private boolean namespaceAware;
    private boolean validating;
    private boolean ignoringElementContentWhitespace;
    private boolean expandEntityReferences = true;
    private boolean ignoringComments;
    private boolean coalescing;
    private boolean xincludeAware;

    protected DocumentBuilderFactory() {}

    public static DocumentBuilderFactory newInstance() {
        return new SimpleDocumentBuilderFactory();
    }
    public static DocumentBuilderFactory newDefaultInstance() { return new SimpleDocumentBuilderFactory(); }
    public static DocumentBuilderFactory newDefaultNSInstance() {
        DocumentBuilderFactory f = new SimpleDocumentBuilderFactory();
        f.setNamespaceAware(true);
        return f;
    }
    public static DocumentBuilderFactory newNSInstance() {
        DocumentBuilderFactory f = new SimpleDocumentBuilderFactory();
        f.setNamespaceAware(true);
        return f;
    }
    public static DocumentBuilderFactory newNSInstance(String factoryClassName, ClassLoader classLoader) {
        return newNSInstance();
    }
    public static DocumentBuilderFactory newInstance(String factoryClassName, ClassLoader classLoader) {
        try {
            Class<?> type = classLoader != null ? classLoader.loadClass(factoryClassName)
                    : Class.forName(factoryClassName);
            return (DocumentBuilderFactory) type.newInstance();
        } catch (Throwable t) {
            throw new FactoryConfigurationError(t);
        }
    }

    public abstract DocumentBuilder newDocumentBuilder() throws ParserConfigurationException;

    public void setNamespaceAware(boolean awareness) { namespaceAware = awareness; }
    public void setValidating(boolean validating) { this.validating = validating; }
    public void setIgnoringElementContentWhitespace(boolean v) { ignoringElementContentWhitespace = v; }
    public void setExpandEntityReferences(boolean v) { expandEntityReferences = v; }
    public void setIgnoringComments(boolean v) { ignoringComments = v; }
    public void setCoalescing(boolean v) { coalescing = v; }
    public boolean isNamespaceAware() { return namespaceAware; }
    public boolean isValidating() { return validating; }
    public boolean isIgnoringElementContentWhitespace() { return ignoringElementContentWhitespace; }
    public boolean isExpandEntityReferences() { return expandEntityReferences; }
    public boolean isIgnoringComments() { return ignoringComments; }
    public boolean isCoalescing() { return coalescing; }
    public abstract void setAttribute(String name, Object value) throws IllegalArgumentException;
    public abstract Object getAttribute(String name) throws IllegalArgumentException;
    public abstract void setFeature(String name, boolean value) throws ParserConfigurationException;
    public abstract boolean getFeature(String name) throws ParserConfigurationException;
    public void setXIncludeAware(boolean state) { xincludeAware = state; }
    public boolean isXIncludeAware() { return xincludeAware; }
}
