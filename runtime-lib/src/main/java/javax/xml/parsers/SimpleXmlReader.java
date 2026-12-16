package javax.xml.parsers;

import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.Reader;
import java.util.HashMap;

import org.apache.harmony.xml.dom.DocumentImpl;
import org.apache.harmony.xml.dom.DOMImplementationImpl;
import org.w3c.dom.Document;
import org.w3c.dom.Element;
import org.xml.sax.ContentHandler;
import org.xml.sax.DTDHandler;
import org.xml.sax.EntityResolver;
import org.xml.sax.ErrorHandler;
import org.xml.sax.InputSource;
import org.xml.sax.Locator;
import org.xml.sax.SAXException;
import org.xml.sax.SAXNotRecognizedException;
import org.xml.sax.SAXNotSupportedException;
import org.xml.sax.SAXParseException;
import org.xml.sax.XMLReader;
import org.xml.sax.helpers.AttributesImpl;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

/** KXml-backed SAX XMLReader + DOM builder shared by javax.xml.parsers. */
final class SimpleXmlReader implements XMLReader {
    private final boolean namespaceAware;
    private ContentHandler contentHandler;
    private DTDHandler dtdHandler;
    private EntityResolver entityResolver;
    private ErrorHandler errorHandler;
    private final HashMap<String, Boolean> features = new HashMap<String, Boolean>();
    private final HashMap<String, Object> properties = new HashMap<String, Object>();

    SimpleXmlReader(boolean namespaceAware) {
        this.namespaceAware = namespaceAware;
    }

    private XmlPullParser openParser(InputSource source)
            throws SAXException, IOException {
        Reader reader = null;
        InputStream stream = null;
        try {
            if (source.getCharacterStream() != null) {
                reader = source.getCharacterStream();
            } else if (source.getByteStream() != null) {
                stream = source.getByteStream();
            } else if (source.getSystemId() != null) {
                String systemId = source.getSystemId();
                if (systemId.startsWith("file:")) {
                    java.net.URI uri = java.net.URI.create(systemId);
                    stream = new FileInputStream(new java.io.File(uri.getPath()));
                } else {
                    stream = new java.io.FileInputStream(systemId);
                }
            } else {
                throw new SAXException("InputSource has no stream or systemId");
            }
            XmlPullParser parser = new com.android.org.kxml2.io.KXmlParser();
            parser.setFeature(XmlPullParser.FEATURE_PROCESS_NAMESPACES, namespaceAware);
            if (reader != null) {
                parser.setInput(reader);
            } else if (source.getEncoding() != null) {
                parser.setInput(stream, source.getEncoding());
            } else {
                parser.setInput(new InputStreamReader(stream));
            }
            return parser;
        } catch (XmlPullParserException e) {
            throw new SAXException(e);
        }
    }

    public Document parseDocument(InputSource source) throws SAXException, IOException {
        XmlPullParser parser = openParser(source);
        DocumentImpl doc = (DocumentImpl) DOMImplementationImpl.getInstance()
                .createDocument(null, null, null);
        java.util.ArrayList<Element> stack = new java.util.ArrayList<Element>();
        try {
            int event = parser.getEventType();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    String ns = parser.getNamespace();
                    String name = parser.getName();
                    Element element = ns == null || ns.length() == 0
                            ? doc.createElement(name)
                            : doc.createElementNS(ns, name);
                    int count = parser.getAttributeCount();
                    for (int i = 0; i < count; i++) {
                        String aNs = parser.getAttributeNamespace(i);
                        String aName = parser.getAttributeName(i);
                        String aValue = parser.getAttributeValue(i);
                        if (aNs == null || aNs.length() == 0) {
                            element.setAttribute(aName, aValue == null ? "" : aValue);
                        } else {
                            element.setAttributeNS(aNs, aName, aValue == null ? "" : aValue);
                        }
                    }
                    if (stack.isEmpty()) {
                        doc.appendChild(element);
                    } else {
                        stack.get(stack.size() - 1).appendChild(element);
                    }
                    stack.add(element);
                } else if (event == XmlPullParser.END_TAG) {
                    if (!stack.isEmpty()) stack.remove(stack.size() - 1);
                } else if (event == XmlPullParser.TEXT || event == XmlPullParser.CDSECT
                        || event == XmlPullParser.IGNORABLE_WHITESPACE
                        || event == XmlPullParser.ENTITY_REF) {
                    if (!stack.isEmpty()) {
                        String text = parser.getText();
                        if (text != null && text.length() > 0) {
                            stack.get(stack.size() - 1).appendChild(doc.createTextNode(text));
                        }
                    }
                } else if (event == XmlPullParser.COMMENT) {
                    if (!stack.isEmpty()) {
                        String text = parser.getText();
                        if (text != null) {
                            stack.get(stack.size() - 1).appendChild(doc.createComment(text));
                        }
                    }
                }
                event = parser.next();
            }
        } catch (XmlPullParserException e) {
            SAXParseException spe = new SAXParseException(e.getMessage(), null, e);
            if (errorHandler != null) errorHandler.fatalError(spe);
            throw spe;
        }
        return doc;
    }

    public void parse(InputSource source) throws SAXException, IOException {
        XmlPullParser parser = openParser(source);
        try {
            if (contentHandler != null) {
                contentHandler.setDocumentLocator(new Locator() {
                    public String getPublicId() { return null; }
                    public String getSystemId() { return source.getSystemId(); }
                    public int getLineNumber() { return -1; }
                    public int getColumnNumber() { return -1; }
                });
                contentHandler.startDocument();
            }
            int event = parser.getEventType();
            while (event != XmlPullParser.END_DOCUMENT) {
                if (event == XmlPullParser.START_TAG) {
                    if (contentHandler != null) {
                        AttributesImpl attrs = new AttributesImpl();
                        int count = parser.getAttributeCount();
                        for (int i = 0; i < count; i++) {
                            String aNs = parser.getAttributeNamespace(i);
                            String aName = parser.getAttributeName(i);
                            attrs.addAttribute(aNs == null ? "" : aNs, aName, aName, "CDATA",
                                    parser.getAttributeValue(i));
                        }
                        String ns = parser.getNamespace();
                        contentHandler.startElement(ns == null ? "" : ns, parser.getName(),
                                parser.getName(), attrs);
                    }
                } else if (event == XmlPullParser.END_TAG) {
                    if (contentHandler != null) {
                        String ns = parser.getNamespace();
                        contentHandler.endElement(ns == null ? "" : ns, parser.getName(),
                                parser.getName());
                    }
                } else if (event == XmlPullParser.TEXT || event == XmlPullParser.CDSECT
                        || event == XmlPullParser.IGNORABLE_WHITESPACE) {
                    if (contentHandler != null) {
                        String text = parser.getText();
                        if (text != null && text.length() > 0) {
                            contentHandler.characters(text.toCharArray(), 0, text.length());
                        }
                    }
                } else if (event == XmlPullParser.PROCESSING_INSTRUCTION) {
                    if (contentHandler != null) {
                        contentHandler.processingInstruction(parser.getText(), null);
                    }
                }
                event = parser.next();
            }
            if (contentHandler != null) contentHandler.endDocument();
        } catch (XmlPullParserException e) {
            SAXParseException spe = new SAXParseException(e.getMessage(), null, e);
            if (errorHandler != null) errorHandler.fatalError(spe);
            throw spe;
        }
    }

    public void parse(String systemId) throws IOException, SAXException {
        parse(new InputSource(systemId));
    }

    public boolean getFeature(String name) throws SAXNotRecognizedException, SAXNotSupportedException {
        Boolean value = features.get(name);
        return value != null && value.booleanValue();
    }
    public void setFeature(String name, boolean value) throws SAXNotRecognizedException, SAXNotSupportedException {
        features.put(name, Boolean.valueOf(value));
    }
    public Object getProperty(String name) throws SAXNotRecognizedException, SAXNotSupportedException {
        return properties.get(name);
    }
    public void setProperty(String name, Object value) throws SAXNotRecognizedException, SAXNotSupportedException {
        properties.put(name, value);
    }
    public void setEntityResolver(EntityResolver resolver) { entityResolver = resolver; }
    public EntityResolver getEntityResolver() { return entityResolver; }
    public void setDTDHandler(DTDHandler handler) { dtdHandler = handler; }
    public DTDHandler getDTDHandler() { return dtdHandler; }
    public void setContentHandler(ContentHandler handler) { contentHandler = handler; }
    public ContentHandler getContentHandler() { return contentHandler; }
    public void setErrorHandler(ErrorHandler handler) { errorHandler = handler; }
    public ErrorHandler getErrorHandler() { return errorHandler; }
}
