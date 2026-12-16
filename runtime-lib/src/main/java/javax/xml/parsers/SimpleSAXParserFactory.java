package javax.xml.parsers;

import org.xml.sax.Parser;
import org.xml.sax.SAXException;
import org.xml.sax.SAXNotRecognizedException;
import org.xml.sax.SAXNotSupportedException;
import org.xml.sax.XMLReader;

final class SimpleSAXParserFactory extends SAXParserFactory {
    public SAXParser newSAXParser() throws ParserConfigurationException, SAXException {
        final boolean nsAware = isNamespaceAware();
        return new SAXParser() {
            public Parser getParser() throws SAXException { return null; }
            public XMLReader getXMLReader() throws SAXException {
                return new SimpleXmlReader(nsAware);
            }
            public boolean isNamespaceAware() { return nsAware; }
            public boolean isValidating() { return false; }
            public void setProperty(String name, Object value)
                    throws SAXNotRecognizedException, SAXNotSupportedException {
            }
            public Object getProperty(String name)
                    throws SAXNotRecognizedException, SAXNotSupportedException {
                return null;
            }
        };
    }
    public void setFeature(String name, boolean value)
            throws ParserConfigurationException, SAXNotRecognizedException, SAXNotSupportedException {
        throw new SAXNotSupportedException(name);
    }
    public boolean getFeature(String name)
            throws ParserConfigurationException, SAXNotRecognizedException, SAXNotSupportedException {
        return false;
    }
}
