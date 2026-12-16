package javax.xml.parsers;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import org.xml.sax.HandlerBase;
import org.xml.sax.InputSource;
import org.xml.sax.Parser;
import org.xml.sax.SAXException;
import org.xml.sax.SAXNotRecognizedException;
import org.xml.sax.SAXNotSupportedException;
import org.xml.sax.XMLReader;
import org.xml.sax.helpers.DefaultHandler;

public abstract class SAXParser {
    protected SAXParser() {}

    public void reset() {}
    public void parse(InputStream is, HandlerBase hb) throws SAXException, IOException {
        parse(new InputSource(is), hb);
    }
    public void parse(InputStream is, HandlerBase hb, String systemId) throws SAXException, IOException {
        InputSource source = new InputSource(is);
        source.setSystemId(systemId);
        parse(source, hb);
    }
    public void parse(InputStream is, DefaultHandler dh) throws SAXException, IOException {
        parse(new InputSource(is), dh);
    }
    public void parse(InputStream is, DefaultHandler dh, String systemId) throws SAXException, IOException {
        InputSource source = new InputSource(is);
        source.setSystemId(systemId);
        parse(source, dh);
    }
    public void parse(String uri, HandlerBase hb) throws SAXException, IOException {
        parse(new InputSource(uri), hb);
    }
    public void parse(String uri, DefaultHandler dh) throws SAXException, IOException {
        parse(new InputSource(uri), dh);
    }
    public void parse(File f, HandlerBase hb) throws SAXException, IOException {
        parse(new InputSource(f.toURI().toString()), hb);
    }
    public void parse(File f, DefaultHandler dh) throws SAXException, IOException {
        parse(new InputSource(f.toURI().toString()), dh);
    }
    public void parse(InputSource is, HandlerBase hb) throws SAXException, IOException {
        if (hb != null) {
            XMLReader reader = getXMLReader();
            reader.setEntityResolver(hb);
            reader.setDTDHandler(hb);
            reader.setErrorHandler(hb);
            reader.parse(is);
        } else {
            getXMLReader().parse(is);
        }
    }
    public void parse(InputSource is, DefaultHandler dh) throws SAXException, IOException {
        if (dh != null) {
            XMLReader reader = getXMLReader();
            reader.setContentHandler(dh);
            reader.setEntityResolver(dh);
            reader.setDTDHandler(dh);
            reader.setErrorHandler(dh);
            reader.parse(is);
        } else {
            getXMLReader().parse(is);
        }
    }
    public abstract Parser getParser() throws SAXException;
    public abstract XMLReader getXMLReader() throws SAXException;
    public abstract boolean isNamespaceAware();
    public abstract boolean isValidating();
    public abstract void setProperty(String name, Object value)
            throws SAXNotRecognizedException, SAXNotSupportedException;
    public abstract Object getProperty(String name)
            throws SAXNotRecognizedException, SAXNotSupportedException;
    public boolean isXIncludeAware() { return false; }
}
